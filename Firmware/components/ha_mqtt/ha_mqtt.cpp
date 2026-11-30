#include "ha_mqtt.hpp"

#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cmath>
#include <memory>
#include <new>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_transport.h"
#include "sdkconfig.h"

namespace watercontrol {

namespace {

const char* TAG = "ha_mqtt";

constexpr const char* kPrefix = "watercontrol";
constexpr const char* kDiscoveryPrefix = "homeassistant";
// Birth/last-will di Home Assistant: "online" quando HA (ri)parte. Serve con un
// broker senza persistenza: se viene riavviato mentre il dispositivo e' gia'
// riconnesso e HA no, le config retained sono perse e le entita' ricompaiono
// solo al prossimo reconnect del dispositivo. Alla nascita di HA si ripete la
// discovery e lo snapshot completo.
constexpr const char* kHaStatusTopic = "homeassistant/status";
// Tentativi massimi di chiusura cooperativa nel distruttore prima di passare a
// esp_mqtt_client_stop(): 50 x 100 ms = 5 s.
constexpr int kShutdownCloseAttempts = 50;

constexpr size_t kTopicLen = 160;
// One shutdown event may coexist with one SDK-generated MQTT event. The
// destructor never posts another shutdown event while the first is pending.
static_assert(CONFIG_MQTT_EVENT_QUEUE_SIZE >= 2, "MQTT shutdown requires two event slots");

// Retry della discovery: parte da 1 s e raddoppia fino a 1 minuto.
constexpr uint32_t kDiscoveryBackoffMinMs = 1000;
constexpr uint32_t kDiscoveryBackoffMaxMs = 60000;


// Confronto ASCII case-insensitive: strncasecmp e' POSIX, non standard C++.
// Home Assistant puo' mandare "ON"/"on" a seconda di come e' scritta l'automazione.
bool equals_ignore_case(const char* a, const char* b, size_t len)
{
    for (size_t i = 0; i < len; ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

bool payload_is(const esp_mqtt_event_t& event, const char* text)
{
    const size_t len = std::strlen(text);
    return event.data_len == static_cast<int>(len) &&
           equals_ignore_case(event.data, text, len);
}

// Bounded JSON writer: rejects truncation and escapes every dynamic string.
//
// I 2048 byte del buffer stanno sull'heap, non sullo stack: allocato come locale
// portava publish_entity() a un frame di 2288 byte, la voce piu' pesante della
// catena di discovery. Da quando la discovery gira sul task di telemetria (vedi
// TelemetryPublisher in main.cpp) quel frame non ci starebbe comodo.
class Json {
public:
    char data[2048]{};
    bool ok = true;
    size_t used = 0;
    void add(const char* format, ...) {
        if (!ok) return;
        va_list ap;
        va_start(ap, format);
        int n = std::vsnprintf(data + used, sizeof(data) - used, format, ap);
        va_end(ap);
        if (n < 0 || static_cast<size_t>(n) >= sizeof(data) - used) { ok = false; return; }
        used += static_cast<size_t>(n);
    }
    void string(const char* value) {
        add("\"");
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(value ? value : ""); *p; ++p) {
            if (*p == '\\' || *p == '"') add("\\%c", *p);
            else if (*p < 32) add("\\u%04x", static_cast<unsigned>(*p));
            else add("%c", *p);
        }
        add("\"");
    }
    void field(const char* key, const char* value) { add(",\"%s\":", key); string(value); }
};

template<size_t N> bool terminated(const char (&s)[N]) { return std::memchr(s, 0, N) != nullptr; }

}  // namespace

const char* to_string(HaCommand command)
{
    switch (command) {
        case HaCommand::ValveOpen:       return "valve_open";
        case HaCommand::ValveClose:      return "valve_close";
        case HaCommand::ValveResetFault: return "valve_reset_fault";
        case HaCommand::ValveExercise:   return "valve_exercise";
        case HaCommand::LeakAcknowledge: return "leak_ack";
        case HaCommand::LeakEnable:      return "leak_enable";
        case HaCommand::LeakDisable:     return "leak_disable";
        case HaCommand::LeakAutoCloseOn: return "leak_auto_close_on";
        case HaCommand::LeakAutoCloseOff: return "leak_auto_close_off";
        case HaCommand::OtaInstall:      return "ota_install";
        case HaCommand::OtaCheck:        return "ota_check";
        case HaCommand::OtaFromUrl:      return "ota_from_url";
        case HaCommand::OtaConfirm:      return "ota_confirm";
    }
    return "invalid";
}

std::unique_ptr<HaMqtt> HaMqtt::create(const HaMqttConfig& config)
{
    if (!terminated(config.uri) || !terminated(config.device_id) ||
        !terminated(config.device_name) || !terminated(config.username) || !terminated(config.password) ||
        config.uri[0] == '\0' || !valid_device_id(config.device_id)) {
        ESP_LOGE(TAG, "uri o device_id mancanti");
        return nullptr;
    }

    std::unique_ptr<HaMqtt> mqtt(new (std::nothrow) HaMqtt());
    if (!mqtt || mqtt->init(config) != ESP_OK) {
        return nullptr;
    }
    return mqtt;
}

esp_err_t HaMqtt::init(const HaMqttConfig& config)
{
    cfg_ = config;

    if (!mutex_.valid() || !shutdown_closed_.valid()) {
        return ESP_ERR_NO_MEM;
    }

    char lwt_topic[kTopicLen];
    topic(lwt_topic, sizeof(lwt_topic), "availability");

    esp_mqtt_client_config_t mqtt_cfg{};
    mqtt_cfg.broker.address.uri = cfg_.uri;
    mqtt_cfg.credentials.client_id = cfg_.device_id;
    if (cfg_.username[0] != '\0') {
        mqtt_cfg.credentials.username = cfg_.username;
        mqtt_cfg.credentials.authentication.password = cfg_.password;
    } else if (cfg_.password[0] != '\0') {
        // Il portale permette di svuotare l'utente lasciando la password salvata:
        // senza questo avviso il risultato era un "Not authorized" ogni 10 s
        // senza una riga che spiegasse il perche'.
        ESP_LOGW(TAG, "password MQTT impostata ma utente vuoto: connessione anonima");
    }
    // Testamento: se il dispositivo sparisce, Home Assistant marca le entita'
    // come non disponibili invece di mostrare l'ultimo valore per sempre.
    mqtt_cfg.session.last_will.topic = lwt_topic;
    mqtt_cfg.session.last_will.msg = "offline";
    mqtt_cfg.session.last_will.msg_len = 7;
    mqtt_cfg.session.last_will.qos = 1;
    mqtt_cfg.session.last_will.retain = 1;
    mqtt_cfg.session.keepalive = 30;
    mqtt_cfg.task.stack_size = 8192;
    // Tetto della coda di uscita, in DRAM interna. A 64 KB un broker irraggiungibile
    // con QoS 1 puo' rosicchiare l'heap proprio mentre il device ritenta la
    // connessione. A 16 KB si perdono messaggi accodati durante outage lunghi, ma
    // Home Assistant riallinea alla riconnessione e lo stato valvola e' retained.
    mqtt_cfg.outbox.limit = 16384;

    client_ = esp_mqtt_client_init(&mqtt_cfg);
    if (client_ == nullptr) {
        ESP_LOGE(TAG, "esp_mqtt_client_init fallita");
        return ESP_FAIL;
    }

    esp_err_t err = esp_mqtt_client_register_event(client_, MQTT_EVENT_ANY,
                                                   &HaMqtt::event_handler, this);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "registrazione handler fallita: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_mqtt_client_start(client_);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_mqtt_client_start fallita: %s", esp_err_to_name(err));
        return err;
    }
    started_ = true;

    ESP_LOGI(TAG, "client avviato: %s device_id=%s", cfg_.uri, cfg_.device_id);
    return ESP_OK;
}

HaMqtt::~HaMqtt()
{
    if (client_ != nullptr) {
        {
            raii::Lock lock(mutex_);
            shutting_down_ = true;
        }
        if (started_) {
            // stop() sends DISCONNECT without draining the outbox, which would
            // cancel the LWT while a queued offline message can still be lost.
            // Close from the MQTT task (under its SDK lock) instead: the broker
            // publishes retained offline via LWT, even with a full outbox or a
            // failed connection. No later queued online can cross that socket.
            // Never destroy this object from its own MQTT callback.
            bool posted = false;
            int attempts = 0;
            while (esp_mqtt_client_get_state(client_) == MQTT_CLIENT_STATE_CONNECTED) {
                // transport_ resta nullo se BEFORE_CONNECT non e' mai arrivato o
                // lo scheme e' anomalo: l'handler non darebbe mai shutdown_closed_
                // e questo ciclo non terminerebbe. Oltre il limite si passa a
                // stop(): perde al piu' l'offline retained, non il controllo.
                if (++attempts > kShutdownCloseAttempts) {
                    ESP_LOGW(TAG, "chiusura cooperativa non confermata: stop forzato");
                    break;
                }
                if (!posted) {
                    // No payload: esp_event_post_to needs no heap allocation.
                    // The event handler uses the registered object context.
                    const esp_err_t err = esp_mqtt_dispatch_custom_event(client_, nullptr);
                    if (err != ESP_OK) {
                        // Event queue full: let its owner drain it, then retry.
                        vTaskDelay(pdMS_TO_TICKS(10));
                        continue;
                    }
                    posted = true;
                }
                if (shutdown_closed_.take(pdMS_TO_TICKS(100))) break;
            }
            esp_mqtt_client_stop(client_);
        }
        esp_mqtt_client_destroy(client_);
        client_ = nullptr;
    }
    ESP_LOGI(TAG, "client MQTT rilasciato");
}

void HaMqtt::topic(char* out, size_t out_len, const char* suffix) const
{
    std::snprintf(out, out_len, "%s/%s/%s", kPrefix, cfg_.device_id, suffix);
}

void HaMqtt::event_handler(void* args, esp_event_base_t /*base*/, int32_t id, void* data)
{
    auto* self = static_cast<HaMqtt*>(args);
    const auto* event = static_cast<esp_mqtt_event_t*>(data);

    switch (static_cast<esp_mqtt_event_id_t>(id)) {
        case MQTT_EVENT_BEFORE_CONNECT: {
            char scheme[8]{};
            const char* end = std::strstr(self->cfg_.uri, "://");
            if (end && static_cast<size_t>(end - self->cfg_.uri) < sizeof(scheme)) {
                std::memcpy(scheme, self->cfg_.uri, end - self->cfg_.uri);
                self->transport_ = esp_mqtt_client_get_transport(self->client_, scheme);
            }
            break;
        }
        case MQTT_USER_EVENT: {
            raii::Lock lock(self->mutex_);
            // During INIT the SDK may already have replaced its transports,
            // while BEFORE_CONNECT is still behind this event in the queue.
            // Wait for CONNECTED to close the refreshed handle in that case.
            if (self->shutting_down_ && self->transport_ &&
                esp_mqtt_client_get_state(self->client_) == MQTT_CLIENT_STATE_CONNECTED) {
                esp_transport_close(self->transport_);
                self->shutdown_closed_.give();
            }
            break;
        }
        case MQTT_EVENT_CONNECTED:
            self->on_connected();
            break;

        case MQTT_EVENT_DISCONNECTED: {
            raii::Lock lock(self->mutex_);
            self->connected_ = false;
            ++self->connection_generation_;
            ESP_LOGW(TAG, "disconnesso dal broker");
            break;
        }

        case MQTT_EVENT_DATA:
            if (event != nullptr) {
                self->on_data(*event);
            }
            break;

        case MQTT_EVENT_ERROR:
            if (event != nullptr && event->error_handle != nullptr) {
                const auto* err = event->error_handle;
                if (err->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
                    // 4 = credenziali errate, 5 = non autorizzato, 2 = client id rifiutato
                    ESP_LOGE(TAG, "connessione rifiutata dal broker: codice %d", err->connect_return_code);
                } else {
                    ESP_LOGE(TAG, "errore MQTT tipo %d, errno socket %d",
                             static_cast<int>(err->error_type), err->esp_transport_sock_errno);
                }
            } else {
                ESP_LOGE(TAG, "errore MQTT");
            }
            break;

        default:
            break;
    }
}

void HaMqtt::on_connected()
{
    {
        raii::Lock lock(mutex_);
        if (shutting_down_) {
            // A reconnect can finish while the destructor waits for stop().
            // It must also end without DISCONNECT, and never request online.
            if (transport_) esp_transport_close(transport_);
            shutdown_closed_.give();
            return;
        }
        connected_ = true;
        snapshot_requested_ = true;
        ++connection_generation_;
        discovery_pending_ = true;
        // Connessione nuova: il backoff accumulato dai tentativi precedenti non
        // deve ritardare la discovery di questa sessione.
        discovery_retry_at_us_ = 0;
        discovery_backoff_ms_ = kDiscoveryBackoffMinMs;
    }
    ESP_LOGI(TAG, "connesso al broker");
}

void HaMqtt::on_data(const esp_mqtt_event_t& event)
{
    { raii::Lock lock(mutex_); if (shutting_down_) return; }
    // Nascita di Home Assistant: si ripetono discovery e snapshot. Un "online"
    // retained (HA configurato cosi') arriva a ogni nostra sottoscrizione, cioe'
    // subito dopo la discovery di connessione, e la raddoppierebbe (27 config
    // QoS 1 retained in piu' nell'outbox): si ignora, la connessione ha gia'
    // fatto il suo giro. Conta solo la nascita effettiva, non retained.
    if (event.topic != nullptr && event.data != nullptr && event.current_data_offset == 0 &&
        event.topic_len == static_cast<int>(std::strlen(kHaStatusTopic)) &&
        std::memcmp(event.topic, kHaStatusTopic, static_cast<size_t>(event.topic_len)) == 0) {
        if (!event.retain && payload_is(event, "online")) {
            raii::Lock lock(mutex_);
            discovery_pending_ = true;
            discovery_retry_at_us_ = 0;
            snapshot_requested_ = true;
            ESP_LOGI(TAG, "Home Assistant online: discovery ripetuta");
        }
        return;
    }
    if (event.topic == nullptr || event.data == nullptr || event.retain ||
        event.current_data_offset != 0 || event.data_len <= 0 ||
        event.data_len >= static_cast<int>(sizeof(HaCommandArgs{}.url)) ||
        event.topic_len <= 0 || event.topic_len >= static_cast<int>(kTopicLen) ||
        event.data_len != event.total_data_len ||
        std::memchr(event.data, 0, static_cast<size_t>(event.data_len)) != nullptr) {
        if (event.data_len >= static_cast<int>(sizeof(HaCommandArgs{}.url)) && !event.retain) {
            ESP_LOGW(TAG, "comando scartato: payload di %d byte, massimo %u", event.data_len,
                     static_cast<unsigned>(sizeof(HaCommandArgs{}.url) - 1));
        }
        return;
    }

    auto topic_is = [&](const char* suffix) {
        char expected[kTopicLen];
        topic(expected, sizeof(expected), suffix);
        return event.topic_len == static_cast<int>(std::strlen(expected)) &&
               std::memcmp(event.topic, expected, static_cast<size_t>(event.topic_len)) == 0;
    };
    HaCommand command;
    HaCommandArgs args;
    bool matched = false;

    if (topic_is("ota/set")) {
        if (payload_is(event, "INSTALL")) {
            command = HaCommand::OtaInstall;
            matched = true;
        } else if (payload_is(event, "CHECK")) {
            command = HaCommand::OtaCheck;
            matched = true;
        } else if (payload_is(event, "CONFIRM")) {
            command = HaCommand::OtaConfirm;
            matched = true;
        } else if (((event.data_len > 7 && std::memcmp(event.data, "http://", 7) == 0) ||
                    (event.data_len > 8 && std::memcmp(event.data, "https://", 8) == 0)) &&
                   event.data_len < static_cast<int>(sizeof(args.url))) {
            // Qualsiasi altro payload che sia un URL: scaricamento diretto.
            for (int i = 0; i < event.data_len; ++i)
                if (static_cast<unsigned char>(event.data[i]) <= 32) return;
            std::memcpy(args.url, event.data, static_cast<size_t>(event.data_len));
            args.url[event.data_len] = '\0';
            command = HaCommand::OtaFromUrl;
            matched = true;
        }
    } else if (topic_is("valve/set")) {
        if (payload_is(event, "OPEN") || payload_is(event, "ON")) {
            command = HaCommand::ValveOpen;
            matched = true;
        } else if (payload_is(event, "CLOSE") || payload_is(event, "OFF")) {
            command = HaCommand::ValveClose;
            matched = true;
        }
    } else if (topic_is("valve/reset_fault") && payload_is(event, "PRESS")) {
        command = HaCommand::ValveResetFault;
        matched = true;
    } else if (topic_is("valve/exercise/run") && payload_is(event, "PRESS")) {
        command = HaCommand::ValveExercise;
        matched = true;
    } else if (topic_is("leak/ack") && payload_is(event, "PRESS")) {
        command = HaCommand::LeakAcknowledge;
        matched = true;
    } else if (topic_is("leak/enable") && (payload_is(event, "ON") || payload_is(event, "OFF"))) {
        command = payload_is(event, "OFF") ? HaCommand::LeakDisable : HaCommand::LeakEnable;
        matched = true;
    } else if (topic_is("leak/auto_close/set") && (payload_is(event, "ON") || payload_is(event, "OFF"))) {
        command = payload_is(event, "OFF") ? HaCommand::LeakAutoCloseOff : HaCommand::LeakAutoCloseOn;
        matched = true;
    }

    if (!matched) {
        ESP_LOGW(TAG, "comando non riconosciuto su topic di lunghezza %d", event.topic_len);
        return;
    }

    HaCommandCallback cb = nullptr;
    void* ctx = nullptr;
    {
        raii::Lock lock(mutex_);
        cb = callback_;
        ctx = callback_ctx_;
    }

    ESP_LOGI(TAG, "comando ricevuto: %s", to_string(command));
    if (cb != nullptr) {
        cb(command, args, ctx);
    }
}

bool HaMqtt::enqueue(const char* full_topic, const char* payload, int qos, bool retain)
{
    if (client_ == nullptr || !connected()) return false;
    const int result = esp_mqtt_client_enqueue(client_, full_topic, payload, 0, qos, retain, true);
    if (result < 0) {
        // -2 = outbox piena: e' congestione, non un errore del client. Chiedere in
        // risposta uno snapshot completo peggiorerebbe la congestione, quindi ci si
        // limita a contarlo; il chiamante ripianifica gia' la pubblicazione.
        raii::Lock lock(mutex_);
        ++dropped_;
        if (result != -2) snapshot_requested_ = true;
        ESP_LOGW(TAG, "accodamento MQTT fallito: %d (scartati %lu)", result,
                 static_cast<unsigned long>(dropped_));
        return false;
    }
    return true;
}

bool HaMqtt::publish(const char* suffix, const char* payload, int qos, bool retain)
{
    char full_topic[kTopicLen];
    topic(full_topic, sizeof(full_topic), suffix);
    return enqueue(full_topic, payload, qos, retain);
}

bool HaMqtt::publish_float(const char* suffix, float value, int decimals, int qos, bool retain)
{
    if (!std::isfinite(value)) return false;
    char payload[48];
    const int n = std::snprintf(payload, sizeof(payload), "%.*f", decimals, static_cast<double>(value));
    return n >= 0 && static_cast<size_t>(n) < sizeof(payload) && publish(suffix, payload, qos, retain);
}

bool HaMqtt::publish_meter(const MeterValues& v)
{
    // I totalizzatori restano QoS 1 retained: sono lo stato che deve sopravvivere a un
    // riavvio del broker. Le grandezze istantanee vanno a QoS 0 non retained: si
    // ripetono ogni 10 s, quindi un campione perso e' irrilevante, mentre a QoS 1
    // occupavano l'outbox (in DRAM interna) fino al PUBACK. Vedi kOutboxLimit.
    //
    // Portata e totale arrivano sempre finiti (il contatore scarta la lettura).
    // Gli altri campi possono essere NaN su un esemplare senza quel sensore: si
    // saltano, senza dichiarare fallita la pubblicazione. Prima un solo NaN
    // faceva ripetere l'intero snapshot ogni secondo invece che ogni 30 s.
    auto secondary = [this](const char* suffix, float value, int decimals, int qos, bool retain) {
        return !std::isfinite(value) || publish_float(suffix, value, decimals, qos, retain);
    };
    bool ok = publish_float("meter/total", v.total_m3, 4);
    ok = publish_float("meter/flow", v.flow_m3h, 3, 0, false) && ok;
    ok = secondary("meter/temperature", v.temperature_c, 2, 0, false) && ok;
    ok = secondary("meter/pressure", v.pressure_mpa * 10.0f, 3, 0, false) && ok;
    ok = secondary("meter/reverse", v.reverse_m3, 4, 1, true) && ok;
    ok = secondary("meter/last_month", v.last_month_m3, 4, 1, true) && ok;
    ok = secondary("meter/hours", v.working_hours, 0, 1, true) && ok;
    char status[16];
    std::snprintf(status, sizeof(status), "%lu", static_cast<unsigned long>(v.status_code));
    return publish("meter/status", status) && ok;
}

bool HaMqtt::publish_ota(const char* installed_version, const char* latest_version,
                         const char* state, int progress)
{
    const char* latest = latest_version && latest_version[0] ? latest_version : installed_version;
    const bool active = state && std::strcmp(state, "downloading") == 0;
    progress = progress < 0 ? 0 : (progress > 100 ? 100 : progress);
    std::unique_ptr<Json> p(new (std::nothrow) Json());
    if (!p) return false;
    Json& payload = *p;
    payload.add("{\"installed_version\":"); payload.string(installed_version);
    payload.field("latest_version", latest);
    payload.add(",\"in_progress\":%s,\"update_percentage\":", active ? "true" : "false");
    if (active) payload.add("%d}", progress); else payload.add("null}");
    bool ok = payload.ok && publish("ota/state", payload.data);
    return publish("ota/status", state ? state : "idle") && ok;
}

bool HaMqtt::publish_diagnostics(uint32_t meter_errors, uint32_t uptime_s, uint32_t free_heap,
                                uint32_t largest_block, uint32_t min_free_internal)
{
    // Diagnostica: QoS 0 non retained. Sono valori ripubblicati di continuo, e a QoS 1
    // erano i primi a riempire l'outbox proprio quando la memoria scarseggiava.
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(uptime_s));
    bool ok = publish("diag/uptime", buf, 0, false);
    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(free_heap));
    ok = publish("diag/heap", buf, 0, false) && ok;
    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(largest_block));
    ok = publish("diag/largest_block", buf, 0, false) && ok;
    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(min_free_internal));
    ok = publish("diag/min_free", buf, 0, false) && ok;
    {
        raii::Lock lock(mutex_);
        std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(dropped_));
    }
    ok = publish("diag/mqtt_dropped", buf, 0, false) && ok;
    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(meter_errors));
    return publish("diag/meter_errors", buf, 0, false) && ok;
}

bool HaMqtt::publish_valve_state(const char* state)
{
    return publish("valve/state", state ? state : "unknown");
}

bool HaMqtt::publish_valve_feedback(const char* feedback, bool fault)
{
    bool ok = publish("valve/feedback", feedback ? feedback : "unavailable");
    return publish("valve/feedback_fault", fault ? "ON" : "OFF") && ok;
}

bool HaMqtt::publish_valve_exercise(const char* result, bool seized)
{
    bool ok = publish("valve/exercise", result ? result : "never");
    return publish("valve/seized", seized ? "ON" : "OFF") && ok;
}

bool HaMqtt::publish_leak(const char* state, const char* reason, float episode_volume_m3,
                          uint32_t episode_seconds)
{
    bool ok = publish("leak/state", state ? state : "idle");
    // Disabling monitoring does not acknowledge a previously latched alarm.
    // Keep HA's alarm sensor on until the stored reason is explicitly cleared.
    const bool alarm = (state && std::strcmp(state, "alarm") == 0) ||
                       (reason && *reason && std::strcmp(reason, "none") != 0);
    ok = publish("leak/alarm", alarm ? "ON" : "OFF") && ok;
    ok = publish("leak/reason", reason ? reason : "none") && ok;
    // leak/state, leak/alarm e leak/reason restano QoS 1 retained: sono l'allarme.
    // Volume e durata dell'erogazione in corso sono telemetria, QoS 0.
    ok = publish_float("leak/volume", episode_volume_m3, 4, 0, false) && ok;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(episode_seconds));
    return publish("leak/duration", buf, 0, false) && ok;
}

bool HaMqtt::publish_availability(bool online) { return publish("availability", online ? "online" : "offline"); }
bool HaMqtt::publish_meter_available(bool online) { return publish("meter/availability", online ? "online" : "offline"); }
bool HaMqtt::publish_leak_enabled(bool enabled) { return publish("leak/enabled", enabled ? "ON" : "OFF"); }
bool HaMqtt::publish_leak_auto_close(bool auto_close) { return publish("leak/auto_close", auto_close ? "ON" : "OFF"); }

bool HaMqtt::valid_device_id(const char* id)
{
    if (!id || !*id) return false;
    size_t n = 0;
    for (; n < sizeof(HaMqttConfig{}.device_id) && id[n]; ++n) {
        const char c = id[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return n < sizeof(HaMqttConfig{}.device_id);
}
bool HaMqtt::needs_snapshot() const { raii::Lock lock(mutex_); return snapshot_requested_; }
bool HaMqtt::take_snapshot_request()
{
    const int64_t now = esp_timer_get_time();
    bool retry;
    bool result;
    uint32_t generation;
    {
        raii::Lock lock(mutex_);
        if (!connected_ || shutting_down_) return false;
        generation = connection_generation_;
        result = snapshot_requested_;
        snapshot_requested_ = false;
        // La discovery si ritenta solo a backoff scaduto: ripeterla a 1 Hz quando
        // l'outbox e' piena la tiene piena e non fa progredire nulla.
        retry = discovery_pending_ && now >= discovery_retry_at_us_;
        if (retry) discovery_pending_ = false;
    }
    if (retry) {
        bool ok = true;
        for (const char* suffix : {"valve/set", "valve/reset_fault", "valve/exercise/run", "leak/ack", "leak/enable", "leak/auto_close/set", "ota/set"}) {
            char t[kTopicLen]; topic(t, sizeof(t), suffix);
            if (esp_mqtt_client_subscribe(client_, t, 1) < 0) ok = false;
        }
        if (esp_mqtt_client_subscribe(client_, kHaStatusTopic, 0) < 0) ok = false;
        // Non si pubblica meter/availability=offline a priori: il LWT copre il
        // "dispositivo sparito", e lo stato vero del contatore arriva con lo
        // snapshot subito dopo. Pubblicato qui, a ogni riconnessione i sensori
        // del contatore passavano unavailable per diversi secondi in HA, con un
        // buco in cronologia e automazioni su "unavailable" scattate a vuoto.
        ok = publish_discovery() && ok;
        ok = publish_availability(true) && ok;
        // L'istante si rilegge QUI: fra la lettura in testa alla funzione e questo
        // punto sono passate quattro subscribe e una ventina di enqueue, ognuna
        // delle quali puo' restare ferma sul lock delle API MQTT per l'intero
        // timeout TCP. Usando il valore vecchio, il "ritenta fra N ms" cadeva
        // regolarmente nel passato e il backoff non frenava proprio nel caso che
        // lo motiva -- outbox piena o rete lenta.
        const int64_t after = esp_timer_get_time();
        raii::Lock lock(mutex_);
        // A disconnect/reconnect while the SDK was sending belongs to a new
        // session. Preserve its fresh discovery request and immediate retry.
        if (generation != connection_generation_) return result || connected_;
        if (!ok) {
            discovery_pending_ = true;
            snapshot_requested_ = true;
            discovery_retry_at_us_ = after + static_cast<int64_t>(discovery_backoff_ms_) * 1000;
            ESP_LOGW(TAG, "discovery incompleta, nuovo tentativo fra %lu ms",
                     static_cast<unsigned long>(discovery_backoff_ms_));
            discovery_backoff_ms_ = discovery_backoff_ms_ >= kDiscoveryBackoffMaxMs / 2
                                        ? kDiscoveryBackoffMaxMs
                                        : discovery_backoff_ms_ * 2;
        } else {
            discovery_backoff_ms_ = kDiscoveryBackoffMinMs;
        }
        result = true;
    }
    return result;
}

bool HaMqtt::connected() const
{
    raii::Lock lock(mutex_);
    return connected_ && !shutting_down_;
}

void HaMqtt::set_command_callback(HaCommandCallback cb, void* ctx)
{
    raii::Lock lock(mutex_);
    callback_ = cb;
    callback_ctx_ = ctx;
}

// --- Home Assistant discovery -----------------------------------------------

bool HaMqtt::publish_entity(const char* component, const char* id, const char* name,
                            const char* state_suffix, const char* command_suffix,
                            const char* extra, bool meter)
{
    char t[kTopicLen];
    std::unique_ptr<Json> p(new (std::nothrow) Json());
    if (!p) { ESP_LOGE(TAG, "memoria insufficiente per la discovery: %s", id); return false; }
    Json& payload = *p;
    payload.add("{\"name\":"); payload.string(name);
    std::snprintf(t, sizeof(t), "%s_%s", cfg_.device_id, id);
    payload.field("uniq_id", t);
    if (state_suffix) { topic(t, sizeof(t), state_suffix); payload.field("stat_t", t); }
    if (command_suffix) { topic(t, sizeof(t), command_suffix); payload.field("cmd_t", t); }
    topic(t, sizeof(t), "availability");
    if (meter) {
        payload.add(",\"avty_mode\":\"all\",\"avty\":[{\"t\":"); payload.string(t);
        topic(t, sizeof(t), "meter/availability");
        payload.add("},{\"t\":"); payload.string(t); payload.add("}]");
    } else payload.field("avty_t", t);
    payload.add(",\"dev\":{\"ids\":["); payload.string(cfg_.device_id); payload.add("]");
    payload.field("name", cfg_.device_name);
    payload.field("mf", "Caleffi+Panda"); payload.field("mdl", "WaterControl ESP32-S3");
    payload.add("}%s}", extra ? extra : "");
    std::snprintf(t, sizeof(t), "%s/%s/%s/%s/config", kDiscoveryPrefix, component, cfg_.device_id, std::strcmp(component, "update") == 0 ? "firmware" : id);
    if (!payload.ok) { ESP_LOGE(TAG, "discovery troppo lungo: %s", id); return false; }
    return enqueue(t, payload.data);
}

bool HaMqtt::publish_sensor_discovery(const char* id, const char* name,
    const char* suffix, const char* unit, const char* device_class,
    const char* state_class, const char* icon, bool diagnostic)
{
    // All metadata here comes from the static table below; no user text.
    char options[384]{};
    size_t n = 0;
    auto add = [&](const char* key, const char* value) {
        if (!value) return;
        const int wrote = std::snprintf(options+n, sizeof(options)-n, ",\"%s\":\"%s\"", key, value);
        if (wrote > 0 && static_cast<size_t>(wrote) < sizeof(options)-n) n += wrote;
    };
    add("unit_of_meas", unit); add("dev_cla", device_class);
    add("stat_cla", state_class); add("ic", icon);
    if (diagnostic) add("ent_cat", "diagnostic");
    return publish_entity("sensor", id, name, suffix, nullptr, options,
                          std::strncmp(suffix, "meter/", 6) == 0);
}

bool HaMqtt::publish_discovery()
{
    // Entita' MQTT "valve", non "switch": conosce open/opening/closed/closing,
    // quindi durante i 10 s di corsa HA mostra la manovra invece di far "tornare
    // indietro" il toggle finche' non arriva lo stato finale. fault/unknown
    // diventano None = stato sconosciuto; il dettaglio resta nel sensore
    // valve_state. uniq_id invariato (<id>_valve): nessuna entita' duplicata.
    bool ok = publish_entity("valve", "valve", "Valvola", "valve/state", "valve/set",
        ",\"dev_cla\":\"water\",\"pl_open\":\"OPEN\",\"pl_cls\":\"CLOSE\","
        "\"stat_open\":\"open\",\"stat_opening\":\"opening\","
        "\"stat_clsd\":\"closed\",\"stat_closing\":\"closing\","
        "\"ic\":\"mdi:valve\",\"val_tpl\":\"{{ 'None' if value in ['fault','unknown'] else value }}\"");
    // La vecchia config retained dello switch va rimossa dal broker (payload
    // vuoto retained): altrimenti dopo l'aggiornamento HA mostra switch e valve
    // insieme, entrambi sul medesimo topic di comando.
    {
        char legacy[kTopicLen];
        std::snprintf(legacy, sizeof(legacy), "%s/switch/%s/valve/config", kDiscoveryPrefix, cfg_.device_id);
        ok = enqueue(legacy, "") && ok;
    }
    ok = publish_entity("button", "valve_reset_fault", "Ripristina guasto valvola", nullptr,
        "valve/reset_fault", ",\"pl_prs\":\"PRESS\",\"ic\":\"mdi:restart-alert\",\"ent_cat\":\"config\"") && ok;
    ok = publish_entity("binary_sensor", "valve_feedback_fault", "Anomalia feedback valvola",
        "valve/feedback_fault", nullptr,
        ",\"pl_on\":\"ON\",\"pl_off\":\"OFF\",\"dev_cla\":\"problem\",\"ent_cat\":\"diagnostic\"") && ok;
    ok = publish_entity("sensor", "valve_feedback", "Feedback valvola", "valve/feedback", nullptr,
        ",\"ic\":\"mdi:electric-switch\",\"ent_cat\":\"diagnostic\"") && ok;
    // Esercizio anti-grippaggio: pulsante per eseguirlo subito, problema se la
    // valvola non si e' mossa, esito dell'ultimo ciclo come diagnostica.
    ok = publish_entity("button", "valve_exercise", "Esercita valvola", nullptr,
        "valve/exercise/run", ",\"pl_prs\":\"PRESS\",\"ic\":\"mdi:valve\",\"ent_cat\":\"config\"") && ok;
    ok = publish_entity("binary_sensor", "valve_seized", "Valvola bloccata", "valve/seized", nullptr,
        ",\"pl_on\":\"ON\",\"pl_off\":\"OFF\",\"dev_cla\":\"problem\"") && ok;
    ok = publish_entity("sensor", "valve_exercise_result", "Esito esercizio valvola", "valve/exercise", nullptr,
        ",\"ic\":\"mdi:cog-refresh\",\"ent_cat\":\"diagnostic\"") && ok;
    ok = publish_entity("binary_sensor", "leak", "Allarme perdita", "leak/alarm", nullptr,
        ",\"pl_on\":\"ON\",\"pl_off\":\"OFF\",\"dev_cla\":\"problem\"") && ok;
    ok = publish_entity("button", "leak_ack", "Riconosci allarme", nullptr, "leak/ack",
        ",\"pl_prs\":\"PRESS\",\"ic\":\"mdi:bell-check\"") && ok;
    ok = publish_entity("switch", "leak_enable", "Protezione perdite", "leak/enabled", "leak/enable",
        ",\"pl_on\":\"ON\",\"pl_off\":\"OFF\",\"ic\":\"mdi:shield-check\"") && ok;
    // A setting, not a primary control: config category keeps it off the
    // default dashboard next to the valve.
    ok = publish_entity("switch", "leak_auto_close", "Chiusura automatica perdite", "leak/auto_close",
        "leak/auto_close/set",
        ",\"pl_on\":\"ON\",\"pl_off\":\"OFF\",\"ic\":\"mdi:water-off\",\"ent_cat\":\"config\"") && ok;
    // Keep the existing unique_id to avoid duplicate entities after upgrade.
    ok = publish_entity("update", "fw", "Firmware", "ota/state", "ota/set",
        ",\"pl_inst\":\"INSTALL\",\"dev_cla\":\"firmware\"") && ok;
    struct Sensor { const char *id, *name, *suffix, *unit, *cls, *state, *icon; bool diagnostic; };
    static const Sensor sensors[] = {
        {"total","Consumo totale","meter/total","m\u00b3","water","total_increasing",nullptr,false},
        {"flow","Portata","meter/flow","m\u00b3/h","volume_flow_rate","measurement",nullptr,false},
        {"temperature","Temperatura acqua","meter/temperature","\u00b0C","temperature","measurement",nullptr,false},
        {"pressure","Pressione","meter/pressure","bar","pressure","measurement",nullptr,false},
        {"valve_state","Stato valvola","valve/state",nullptr,nullptr,nullptr,"mdi:valve",false},
        {"leak_reason","Motivo allarme","leak/reason",nullptr,nullptr,nullptr,"mdi:water-alert",false},
        {"reverse","Consumo inverso","meter/reverse","m\u00b3","water","total_increasing",nullptr,false},
        {"last_month","Consumo mese scorso","meter/last_month","m\u00b3","water",nullptr,nullptr,false},
        {"hours","Ore di funzionamento","meter/hours","h","duration","total_increasing",nullptr,false},
        {"meter_status","Stato contatore","meter/status",nullptr,nullptr,nullptr,"mdi:gauge",true},
        // measurement, non total_increasing: e' il volume dell'erogazione IN CORSO
        // e torna a zero a ogni episodio. Come total_increasing HA leggeva ogni
        // azzeramento come reset del contatore e sommava gli episodi ai consumi.
        // Senza device_class: "water" ammette solo total/total_increasing e con
        // measurement HA logga un avviso a ogni avvio (sensor/const.py).
        {"leak_volume","Volume erogazione","leak/volume","m\u00b3",nullptr,"measurement",nullptr,false},
        {"leak_duration","Durata erogazione","leak/duration","s","duration","measurement",nullptr,false},
        {"uptime","Uptime","diag/uptime","s","duration",nullptr,nullptr,true},
        {"heap","Memoria libera","diag/heap","B",nullptr,"measurement",nullptr,true},
        {"largest_block","Blocco contiguo max","diag/largest_block","B",nullptr,"measurement",nullptr,true},
        {"min_free","Minimo RAM interna","diag/min_free","B",nullptr,"measurement",nullptr,true},
        {"mqtt_dropped","Messaggi MQTT scartati","diag/mqtt_dropped",nullptr,nullptr,"total_increasing",nullptr,true},
        {"meter_errors","Errori lettura contatore","diag/meter_errors",nullptr,nullptr,"total_increasing",nullptr,true},
        {"ota_status","Stato aggiornamento","ota/status",nullptr,nullptr,nullptr,nullptr,true}
    };
    for (const auto& sensor : sensors)
        ok = publish_sensor_discovery(sensor.id, sensor.name, sensor.suffix, sensor.unit,
                                       sensor.cls, sensor.state, sensor.icon, sensor.diagnostic) && ok;
    return ok;
}

}  // namespace watercontrol
