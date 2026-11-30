#include "provisioning.hpp"
#include "multipart_header.hpp"
#include "input_validation.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_random.h"
#include "sdkconfig.h"
#include "esp_timer.h"
#include "mbedtls/base64.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace watercontrol {

namespace {

const char* TAG = "provisioning";

constexpr size_t kBodyLen = 1024;
#ifdef CONFIG_LWIP_IPV6
constexpr bool kMqttIpv6 = true;
#else
constexpr bool kMqttIpv6 = false;
#endif

using provisioning_input::form_field;
using provisioning_input::valid_form_body;

}  // namespace

std::unique_ptr<ProvisioningServer> ProvisioningServer::create(ConfigStore& store,
                                                               WaterControlSettings& settings,
                                                               OtaUpdater* ota)
{
    std::unique_ptr<ProvisioningServer> server(new (std::nothrow) ProvisioningServer(store, settings, ota));
    if (!server || server->init() != ESP_OK) {
        return nullptr;
    }
    return server;
}

esp_err_t ProvisioningServer::init()
{
    if (!settings_mutex_.valid() || !write_mutex_.valid()) return ESP_ERR_NO_MEM;
    if (settings_.admin_password[0] == 0 ||
        std::memchr(settings_.admin_password, 0, sizeof(settings_.admin_password)) == nullptr)
        return ESP_ERR_INVALID_ARG;
    settings_.sanitize();
    unsigned char random[32];
    esp_fill_random(random, sizeof(random));
    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof(random); ++i) {
        csrf_token_[2 * i] = hex[random[i] >> 4];
        csrf_token_[2 * i + 1] = hex[random[i] & 15];
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    // Il default (7) piu' i 3 socket interni di httpd esauriva i 10 di lwIP:
    // poche connessioni inattive dalla LAN, anche non autenticate, impedivano a
    // MQTT di riconnettersi e all'OTA di aprire il download. Un browser ne usa 1-3.
    config.max_open_sockets = 4;
    config.stack_size = 6144;  // le pagine si compongono su buffer di stack

    esp_err_t err = httpd_start(&server_, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start fallita: %s", esp_err_to_name(err));
        server_ = nullptr;
        return err;
    }

    const httpd_uri_t root{"/", HTTP_GET, &ProvisioningServer::handle_root, this};
    const httpd_uri_t save{"/save", HTTP_POST, &ProvisioningServer::handle_save, this};
    const httpd_uri_t status{"/status", HTTP_GET, &ProvisioningServer::handle_status, this};
    const httpd_uri_t update{"/update", HTTP_POST, &ProvisioningServer::handle_update, this};
    const httpd_uri_t csrf{"/csrf", HTTP_GET, &ProvisioningServer::handle_csrf, this};
    const httpd_uri_t confirm{"/confirm", HTTP_POST, &ProvisioningServer::handle_confirm, this};

    for (const auto* uri : {&root, &save, &status, &update, &csrf, &confirm}) {
        err = httpd_register_uri_handler(server_, uri);
        if (err != ESP_OK) return err;
    }

    ESP_LOGI(TAG, "server di configurazione attivo sulla porta %d", config.server_port);
    return ESP_OK;
}

ProvisioningServer::~ProvisioningServer()
{
    stopping_.store(true);
    if (server_ != nullptr) {
        // A failed stop leaves handlers registered with user_ctx=this. Do not
        // silently free their context when the server could still execute it.
        ESP_ERROR_CHECK(httpd_stop(server_));
        server_ = nullptr;
        ESP_LOGI(TAG, "server di configurazione fermato");
    }
}

bool ProvisioningServer::authenticate(httpd_req_t* req) const
{
    char header[192]{};
    unsigned char decoded[128]{};
    size_t decoded_len = 0;
    bool accepted = false;
    if (httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof(header)) == ESP_OK &&
        std::strncmp(header, "Basic ", 6) == 0 &&
        mbedtls_base64_decode(decoded, sizeof(decoded), &decoded_len,
                             reinterpret_cast<const unsigned char*>(header + 6),
                             std::strlen(header + 6)) == 0) {
        raii::Lock lock(settings_mutex_);
        accepted = provisioning_input::credentials_match(decoded, decoded_len, settings_.admin_password);
    }
    if (!accepted) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"WaterControl\"");
        httpd_resp_send(req, "Autenticazione richiesta", HTTPD_RESP_USE_STRLEN);
    }
    return accepted;
}

bool ProvisioningServer::authorize_write(httpd_req_t* req) const
{
    char token[65]{}, origin[192]{}, host[160]{};
    bool accepted = httpd_req_get_hdr_value_str(req, "X-CSRF-Token", token, sizeof(token)) == ESP_OK &&
                    provisioning_input::csrf_token_matches(token, csrf_token_);
    const esp_err_t origin_result = httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin));
    if (origin_result == ESP_OK || httpd_req_get_hdr_value_len(req, "Origin") != 0) {
        accepted = accepted && origin_result == ESP_OK &&
                   httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK &&
                   provisioning_input::same_origin(origin, host);
    }
    if (!accepted) {
        httpd_resp_set_status(req, "403 Forbidden");
        httpd_resp_send(req, "Token CSRF o origine non validi; ricaricare la pagina", HTTPD_RESP_USE_STRLEN);
    }
    return accepted;
}

esp_err_t ProvisioningServer::handle_csrf(httpd_req_t* req)
{
    auto* self = static_cast<ProvisioningServer*>(req->user_ctx);
    if (!self->authenticate(req)) return ESP_FAIL;
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, self->csrf_token_, HTTPD_RESP_USE_STRLEN);
}

esp_err_t ProvisioningServer::handle_root(httpd_req_t* req)
{
    auto* self = static_cast<ProvisioningServer*>(req->user_ctx);
    if (!self->authenticate(req)) return ESP_FAIL;
    WaterControlSettings s;
    { raii::Lock lock(self->settings_mutex_); s = self->settings_; }

    // La password Wi-Fi non viene mai rimandata al browser: il campo resta vuoto
    // e, se lasciato vuoto, il salvataggio conserva quella esistente.
    //
    // La pagina si compone sull'heap, non sullo stack: con page[2560] questo frame
    // pesava 3216 byte, il 52% dei 6144 del task httpd, e lasciava 1008 byte per
    // tutta la catena httpd_resp_send + snprintf + log. Stesso motivo, e stesso
    // schema, del buffer di trasferimento in handle_update().
    // 6144: +512 per il riquadro "Valvola" (esercizio anti-blocco).
    constexpr size_t kPageLen = 6144;
    std::unique_ptr<char[]> page(new (std::nothrow) char[kPageLen]);
    if (!page) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "memoria insufficiente");
        return ESP_ERR_NO_MEM;
    }
    constexpr size_t kEscapedLen = WaterControlSettings::kStrLen * 6;
    std::unique_ptr<char[]> escaped(new (std::nothrow) char[kEscapedLen * 6]);
    if (!escaped) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "memoria insufficiente");
    const char* fields[] = {s.device_name, s.device_id, s.wifi_ssid, s.mqtt_uri, s.mqtt_user, OtaUpdater::running_version()};
    for (size_t i = 0; i < 6; ++i) {
        if (!provisioning_input::escape(fields[i], escaped.get() + i * kEscapedLen, kEscapedLen, false))
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "configurazione non valida");
    }
    const int page_len = std::snprintf(page.get(), kPageLen,
        "<!doctype html><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>WaterControl</title>"
        "<style>body{font-family:system-ui,sans-serif;max-width:30rem;margin:2rem auto;padding:0 1rem}"
        "h1{font-size:1.3rem}label{display:block;margin:.8rem 0 .2rem;font-size:.9rem}"
        "input{width:100%%;padding:.5rem;box-sizing:border-box}"
        "fieldset{border:1px solid #ccc;margin:1rem 0;padding:.5rem 1rem 1rem}"
        "button{margin-top:1rem;padding:.6rem 1.2rem}</style>"
        "<h1>WaterControl &mdash; configurazione</h1>"
        "<form method=post action=/save>"
        "<fieldset><legend>Dispositivo</legend>"
        "<label>Nome dispositivo</label><input name=dname value='%s' maxlength=47 required>"
        "<small>Massimo 47 byte UTF-8; gli accenti possono occupare piu' byte.</small>"
        "<label>ID dispositivo</label><input value='%s' readonly></fieldset>"
        "<fieldset><legend>Wi-Fi</legend>"
        "<label>SSID</label><input name=ssid value='%s' required>"
        "<label>Password (vuoto = invariata)</label><input name=wpass type=password></fieldset>"
        "<fieldset><legend>MQTT</legend>"
        "<label>Broker URI</label><input name=muri value='%s'>"
        "<label>Utente</label><input name=muser value='%s'>"
        "<label>Password (vuoto = invariata)</label><input name=mpass type=password></fieldset>"
        "<fieldset><legend>Contatore</legend>"
        "<label>Indirizzo Modbus</label><input name=maddr type=number min=1 max=247 value='%u'>"
        "<label>Baud rate</label><input name=mbaud type=number value='%lu'></fieldset>"
        "<fieldset><legend>Protezione perdite</legend>"
        "<label>Soglia portata (m3/h)</label><input name=lflow value='%.3f'>"
        "<label>Flusso continuo max (minuti)</label><input name=lmin type=number value='%lu'>"
        "<label>Volume max per erogazione (m3)</label><input name=lvol value='%.3f'>"
        "<label>Chiusura automatica (0/1)</label><input name=lclose type=number min=0 max=1 value='%d'>"
        "</fieldset>"
        "<fieldset><legend>Valvola</legend>"
        "<label>Esercizio anti-blocco ogni (giorni, 0 = mai)</label>"
        "<input name=vexd type=number min=0 max=90 value='%lu'>"
        "</fieldset>"
        "<button type=submit>Salva e riavvia</button></form>"
        "<hr><h2 style='font-size:1.1rem'>Aggiornamento firmware</h2>"
        "<p style='font-size:.85rem;color:#666'>Versione installata: <b>%s</b></p>"
        "<form method=post action=/update enctype=multipart/form-data>"
        "<input type=file name=firmware accept='.bin' required>"
        "<button type=submit>Carica e riavvia</button></form>"
        "<p style='font-size:.8rem;color:#666'>Il file viene scritto sullo slot "
        "inattivo. Se l'immagine non e' valida il firmware attuale resta intatto.</p>"
        "%s"
        "<noscript>Abilitare JavaScript per salvare o aggiornare il firmware.</noscript>"
        "<script>document.querySelectorAll('form').forEach(f=>f.onsubmit=async e=>{"
        "e.preventDefault();const b=f.querySelector('button');b.disabled=true;try{"
        "const data=new FormData(f);const a=f.action;const r=await fetch(a,{method:'POST',"
        "headers:{'X-CSRF-Token':'%s'},body:a.endsWith('/save')?new URLSearchParams(data):a.endsWith('/confirm')?null:data});"
        "const text=await r.text();if(!r.ok)throw new Error(text);"
        "document.open();document.write(text);document.close();"
        "}catch(e){alert(e.message);b.disabled=false;}});</script>",
        escaped.get(), escaped.get() + kEscapedLen, escaped.get() + 2 * kEscapedLen,
        escaped.get() + 3 * kEscapedLen, escaped.get() + 4 * kEscapedLen,
        static_cast<unsigned>(s.meter_slave_addr), static_cast<unsigned long>(s.meter_baud),
        static_cast<double>(s.leak_flow_threshold),
        static_cast<unsigned long>(s.leak_continuous_min),
        static_cast<double>(s.leak_volume_limit), s.leak_auto_close ? 1 : 0,
        static_cast<unsigned long>(s.valve_exercise_days),
        escaped.get() + 5 * kEscapedLen,
        // Mostrato solo quando c'e' davvero qualcosa da confermare.
        self->ota_ != nullptr && self->ota_->pending_verify()
            ? "<form method=post action=/confirm style='border:1px solid #c60;padding:.5rem 1rem;margin-top:1rem'>"
              "<p style='font-size:.85rem;color:#c60'><b>Firmware in attesa di conferma.</b> "
              "Senza conferma automatica (rete, broker, contatore, valvola) o manuale il "
              "dispositivo torna alla versione precedente.</p>"
              "<button type=submit>Conferma firmware</button></form>"
            : "",
        self->csrf_token_);
    if (page_len < 0 || static_cast<size_t>(page_len) >= kPageLen)
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "pagina troppo lunga");

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Content-Security-Policy", "frame-ancestors 'none'");
    return httpd_resp_send(req, page.get(), HTTPD_RESP_USE_STRLEN);
}

esp_err_t ProvisioningServer::handle_save(httpd_req_t* req)
{
    auto* self = static_cast<ProvisioningServer*>(req->user_ctx);
    if (!self->authenticate(req)) return ESP_FAIL;
    if (!self->authorize_write(req)) return ESP_FAIL;
    if (self->ota_ == nullptr) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_send(req, "Riavvio protetto non disponibile", HTTPD_RESP_USE_STRLEN);
    }

    if (req->content_len <= 0 || req->content_len >= static_cast<int>(kBodyLen)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "corpo troppo lungo");
        return ESP_FAIL;
    }

    char body[kBodyLen];
    size_t received = 0;
    const int64_t receive_started = esp_timer_get_time();
    while (received < req->content_len) {
        if (self->stopping_.load() || esp_timer_get_time() - receive_started > 10000000) return ESP_FAIL;
        const int count = httpd_req_recv(req, body + received, req->content_len - received);
        if (count <= 0) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "corpo incompleto");
            return ESP_FAIL;
        }
        received += static_cast<size_t>(count);
    }
    body[received] = '\0';
    if (self->stopping_.load()) return ESP_FAIL;

    if (std::memchr(body, '\0', received) != nullptr || !valid_form_body(body)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                            "Form non valido: ID dispositivo non modificabile; verificare campi e lunghezze");
        return ESP_FAIL;
    }
    char device_name[sizeof(WaterControlSettings{}.device_name)]{};
    const bool rename = form_field(body, "dname", device_name, sizeof(device_name));
    if (rename && !WaterControlSettings::valid_device_name(device_name)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                            "Nome dispositivo: da 1 a 47 byte UTF-8, non vuoto e senza caratteri di controllo");
        return ESP_FAIL;
    }

    {
        raii::Lock transaction(self->write_mutex_);
        // Il lock copre copia, validazione e salvataggio NVS, e si rilascia PRIMA
        // della httpd_resp_send(): su una socket semiaperta quella blocca fino al
        // timeout del server (5 s di default), e tenerlo anche li' fermava il
        // task main su set_leak_enabled(). Oggi il main usa un try-lock e ritenta
        // dal ciclo, quindi non si blocca comunque; il lock resta necessario per
        // non sovrascrivere lk_on con la copia vecchia dopo un leak/enable
        // concorrente.
        WaterControlSettings s;
        { raii::Lock lock(self->settings_mutex_); s = self->settings_; }
        if (rename) std::memcpy(s.device_name, device_name, sizeof(s.device_name));

        char value[128];

        if (form_field(body, "ssid", value, sizeof(value)) && value[0] != '\0') {
            std::snprintf(s.wifi_ssid, sizeof(s.wifi_ssid), "%.*s", static_cast<int>(sizeof(s.wifi_ssid) - 1), value);
        }
        // Le password si aggiornano solo se il campo e' stato compilato.
        if (form_field(body, "wpass", value, sizeof(value)) && value[0] != '\0') {
            std::snprintf(s.wifi_password, sizeof(s.wifi_password), "%.*s", static_cast<int>(sizeof(s.wifi_password) - 1), value);
        }
        if (form_field(body, "muri", value, sizeof(value)) && value[0] != '\0') {
            if (!provisioning_input::mqtt_uri(value, sizeof(s.mqtt_uri), kMqttIpv6))
                return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                          "URI MQTT non valido: usare mqtt://host[:porta]");
            std::snprintf(s.mqtt_uri, sizeof(s.mqtt_uri), "%.*s", static_cast<int>(sizeof(s.mqtt_uri) - 1), value);
        }
        if (form_field(body, "muser", value, sizeof(value))) {
            std::snprintf(s.mqtt_user, sizeof(s.mqtt_user), "%.*s", static_cast<int>(sizeof(s.mqtt_user) - 1), value);
        }
        if (form_field(body, "mpass", value, sizeof(value)) && value[0] != '\0') {
            std::snprintf(s.mqtt_password, sizeof(s.mqtt_password), "%.*s", static_cast<int>(sizeof(s.mqtt_password) - 1), value);
        }
        const auto bad_number = [req]() {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "valore numerico non valido");
        };
        uint32_t number = 0;
        if (form_field(body, "maddr", value, sizeof(value))) {
            if (!provisioning_input::unsigned_number(value, 1, 247, number)) return bad_number();
            s.meter_slave_addr = static_cast<uint8_t>(number);
        }
        if (form_field(body, "mbaud", value, sizeof(value)) &&
            !provisioning_input::unsigned_number(value, 300, 921600, s.meter_baud)) return bad_number();
        if (form_field(body, "lflow", value, sizeof(value)) &&
            !provisioning_input::real_number(value, 0, 1000, s.leak_flow_threshold)) return bad_number();
        if (form_field(body, "lmin", value, sizeof(value)) &&
            !provisioning_input::unsigned_number(value, 0, 10080, s.leak_continuous_min)) return bad_number();
        if (form_field(body, "lvol", value, sizeof(value)) &&
            !provisioning_input::real_number(value, 0, 10000, s.leak_volume_limit)) return bad_number();
        if (form_field(body, "lclose", value, sizeof(value))) {
            if (!provisioning_input::unsigned_number(value, 0, 1, number)) return bad_number();
            s.leak_auto_close = number != 0;
        }
        if (form_field(body, "vexd", value, sizeof(value)) &&
            !provisioning_input::unsigned_number(value, 0, 90, s.valve_exercise_days)) return bad_number();
        s.sanitize();

        const esp_err_t err = s.save(self->store_);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "salvataggio fallito: %s", esp_err_to_name(err));
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "salvataggio fallito");
            return err;
        }

        ESP_LOGI(TAG, "configurazione salvata");
        { raii::Lock lock(self->settings_mutex_); self->settings_ = s; }
        s.log();
    } // Release NVS transaction before response/reboot.

    // Never bypass the OTA reboot guard: relays/meter/settings must be quiescent.
    const esp_err_t reboot_err = self->ota_->request_reboot();
    if (reboot_err != ESP_OK) {
        ESP_LOGE(TAG, "configurazione salvata, riavvio non accodato: %s", esp_err_to_name(reboot_err));
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_send(req, "Configurazione salvata; riavvio non disponibile. Riprovare piu' tardi.", HTTPD_RESP_USE_STRLEN);
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req,
                    "<!doctype html><meta charset=utf-8>"
                    "<body style='font-family:system-ui;margin:3rem'>"
                    "<h1>Salvato</h1><p>Riavvio richiesto: attendo le condizioni sicure.</p>",
                    HTTPD_RESP_USE_STRLEN);
}

esp_err_t ProvisioningServer::handle_status(httpd_req_t* req)
{
    auto* self = static_cast<ProvisioningServer*>(req->user_ctx);
    if (!self->authenticate(req)) return ESP_FAIL;
    WaterControlSettings s;
    { raii::Lock lock(self->settings_mutex_); s = self->settings_; }

    constexpr size_t kEscapedLen = WaterControlSettings::kStrLen * 6;
    std::unique_ptr<char[]> escaped(new (std::nothrow) char[kEscapedLen * 4]);
    constexpr size_t kJsonLen = 2048;
    std::unique_ptr<char[]> json(new (std::nothrow) char[kJsonLen]);
    if (!escaped || !json) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "memoria insufficiente");
    const char* fields[] = {s.device_id, s.device_name, s.wifi_ssid, s.mqtt_uri};
    for (size_t i = 0; i < 4; ++i) {
        if (!provisioning_input::escape(fields[i], escaped.get() + i * kEscapedLen, kEscapedLen, true))
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "configurazione non valida");
    }
    const int json_len = std::snprintf(json.get(), kJsonLen,
                  "{\"device_id\":\"%s\",\"device_name\":\"%s\",\"wifi_ssid\":\"%s\",\"mqtt_uri\":\"%s\","
                  "\"meter_addr\":%u,\"meter_baud\":%lu,\"leak_enabled\":%s,"
                  "\"leak_auto_close\":%s,\"free_heap\":%lu}",
                  escaped.get(), escaped.get() + kEscapedLen, escaped.get() + 2 * kEscapedLen,
                  escaped.get() + 3 * kEscapedLen,
                  static_cast<unsigned>(s.meter_slave_addr),
                  static_cast<unsigned long>(s.meter_baud),
                  s.leak_guard_enabled ? "true" : "false",
                  s.leak_auto_close ? "true" : "false",
                  static_cast<unsigned long>(esp_get_free_heap_size()));
    if (json_len < 0 || static_cast<size_t>(json_len) >= kJsonLen)
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "stato troppo lungo");

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json.get(), HTTPD_RESP_USE_STRLEN);
}

esp_err_t ProvisioningServer::handle_update(httpd_req_t* req)
{
    auto* self = static_cast<ProvisioningServer*>(req->user_ctx);
    if (!self->authenticate(req)) return ESP_FAIL;
    if (!self->authorize_write(req)) return ESP_FAIL;

    if (self->ota_ == nullptr) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA non disponibile");
        return ESP_FAIL;
    }

    int remaining = req->content_len;
    if (remaining <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "corpo vuoto");
        return ESP_FAIL;
    }

    // Il form del browser manda multipart/form-data; curl --data-binary manda il
    // .bin nudo. Si accettano entrambi.
    //
    // Nel multipart la lunghezza esatta del firmware e' calcolabile: si tolgono
    // gli header della parte (fino al primo CRLFCRLF) e il terminatore finale
    // "\r\n--<boundary>--\r\n", lungo boundary+8. Cosi' non serve cercare il
    // boundary nel flusso, che su un buffer a blocchi e' fragile.
    size_t trailer = 0;
    char content_type[128] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", content_type, sizeof(content_type));

    const char* boundary = std::strstr(content_type, "boundary=");
    const bool multipart = (boundary != nullptr);
    if (multipart) {
        // Il boundary puo' essere quotato e puo' essere seguito da altri
        // parametri dopo un ';'. Misurarlo con una strlen secca sbaglia il conto
        // del terminatore e tronca o allunga in silenzio l'immagine scritta.
        const char* b = boundary + 9;
        if (*b == 0x22) {
            ++b;
        }
        size_t blen = 0;
        while (b[blen] != 0 && b[blen] != 0x22 && b[blen] != ';' && b[blen] != ' ') {
            ++blen;
        }
        trailer = blen + 8;  // CRLF + "--" + boundary + "--" + CRLF
    }

    constexpr size_t kChunkLen = 2048;
    // Keep the large I/O buffer off the HTTP task's stack. Header parsing needs
    // only a four-byte sliding window, regardless of TCP fragmentation.
    std::unique_ptr<char[]> buf(new (std::nothrow) char[kChunkLen]);
    if (!buf) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "memoria insufficiente");
        return ESP_ERR_NO_MEM;
    }
    MultipartHeader header;
    bool started = false;
    size_t firmware_len = 0;
    size_t written = 0;
    const int64_t receive_started = esp_timer_get_time();

    while (remaining > 0) {
        if (self->stopping_.load() || esp_timer_get_time() - receive_started > 120000000) {
            if (started) self->ota_->push_abort();
            return ESP_FAIL;
        }
        const int want = (remaining < static_cast<int>(kChunkLen)) ? remaining
                                                                 : static_cast<int>(kChunkLen);
        const int received = httpd_req_recv(req, buf.get(), want);
        if (received <= 0) {
            ESP_LOGE(TAG, "ricezione interrotta con %d byte residui", remaining);
            if (started) self->ota_->push_abort();
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "trasferimento interrotto");
            return ESP_FAIL;
        }
        remaining -= received;
        if (self->stopping_.load()) {
            if (started) self->ota_->push_abort();
            return ESP_FAIL;
        }

        const char* chunk = buf.get();
        size_t chunk_len = static_cast<size_t>(received);

        if (!started) {
            if (multipart) {
                bool header_complete = false;
                while (chunk_len > 0) {
                    const auto result = header.consume(*chunk++);
                    --chunk_len;
                    if (result == MultipartHeader::Result::TooLong) {
                        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                            "header multipart troppo lungo");
                        return ESP_FAIL;
                    }
                    if (result == MultipartHeader::Result::Complete) {
                        header_complete = true;
                        break;
                    }
                }
                if (!header_complete) {
                    if (remaining > 0) {
                        continue;  // header incompleto: serve un'altra lettura
                    }
                    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "multipart malformato");
                    return ESP_FAIL;
                }
                const size_t header_len = header.size();
                if (static_cast<size_t>(req->content_len) <= header_len + trailer) {
                    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "file vuoto");
                    return ESP_FAIL;
                }
                firmware_len = static_cast<size_t>(req->content_len) - header_len - trailer;
            } else {
                firmware_len = static_cast<size_t>(req->content_len);
            }

            const esp_err_t err = self->ota_->push_begin(firmware_len);
            if (err != ESP_OK) {
                httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                    "impossibile avviare l'aggiornamento");
                return err;
            }
            started = true;
        }

        // Non scrivere oltre la lunghezza del firmware: la coda e' il
        // terminatore multipart, non firmware.
        if (written + chunk_len > firmware_len) {
            chunk_len = firmware_len - written;
        }

        if (chunk_len > 0) {
            const esp_err_t err = self->ota_->push_write(chunk, chunk_len);
            if (err != ESP_OK) {
                self->ota_->push_abort();
                httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "scrittura fallita");
                return err;
            }
            written += chunk_len;
        }
    }

    if (!started || written != firmware_len) {
        ESP_LOGE(TAG, "attesi %u byte, scritti %u", static_cast<unsigned>(firmware_len),
                 static_cast<unsigned>(written));
        if (started) self->ota_->push_abort();
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "immagine incompleta");
        return ESP_FAIL;
    }

    const esp_err_t err = self->ota_->push_finish();
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "immagine rifiutata: firmware attuale invariato");
        return err;
    }

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    const esp_err_t response_err = httpd_resp_send(req,
                           "<!doctype html><meta charset=utf-8>"
                           "<body style='font-family:system-ui;margin:3rem'>"
                           "<h1>Firmware caricato</h1>"
                           "<p>Il dispositivo si riavvia sulla nuova versione.</p>",
                           HTTPD_RESP_USE_STRLEN);
    const esp_err_t reboot_err = self->ota_->request_reboot();
    if (reboot_err != ESP_OK) ESP_LOGE(TAG, "riavvio non accodato: %s", esp_err_to_name(reboot_err));
    return response_err;
}

esp_err_t ProvisioningServer::handle_confirm(httpd_req_t* req)
{
    auto* self = static_cast<ProvisioningServer*>(req->user_ctx);
    if (!self->authenticate(req)) return ESP_FAIL;
    if (!self->authorize_write(req)) return ESP_FAIL;
    if (self->ota_ == nullptr) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_send(req, "OTA non disponibile", HTTPD_RESP_USE_STRLEN);
    }
    if (!self->ota_->pending_verify()) {
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        return httpd_resp_send(req, "Nessuna immagine da confermare: il firmware in esecuzione e' gia' valido.",
                               HTTPD_RESP_USE_STRLEN);
    }
    ESP_LOGW(TAG, "conferma manuale dell'immagine richiesta dal portale");
    const esp_err_t err = self->ota_->confirm_running_image();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "conferma fallita: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "conferma fallita");
        return err;
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req,
                    "<!doctype html><meta charset=utf-8>"
                    "<body style='font-family:system-ui;margin:3rem'>"
                    "<h1>Firmware confermato</h1><p>Il rollback automatico e' annullato.</p>",
                    HTTPD_RESP_USE_STRLEN);
}

esp_err_t ProvisioningServer::set_leak_enabled(bool enabled)
{
    raii::Lock transaction(write_mutex_, std::try_to_lock);
    if (!transaction.owns_lock()) return ESP_ERR_TIMEOUT;
    // Solo questa chiave: non riscrivere altre impostazioni durante un comando MQTT.
    esp_err_t err = store_.set_bool("lk_on", enabled);
    if (err == ESP_OK) err = store_.commit();
    if (err == ESP_OK) {
        raii::Lock lock(settings_mutex_);
        settings_.leak_guard_enabled = enabled;
    }
    return err;
}

esp_err_t ProvisioningServer::set_leak_auto_close(bool auto_close)
{
    raii::Lock transaction(write_mutex_, std::try_to_lock);
    if (!transaction.owns_lock()) return ESP_ERR_TIMEOUT;
    // Only this key, as in set_leak_enabled().
    esp_err_t err = store_.set_bool("lk_close", auto_close);
    if (err == ESP_OK) err = store_.commit();
    if (err == ESP_OK) {
        raii::Lock lock(settings_mutex_);
        settings_.leak_auto_close = auto_close;
    }
    return err;
}

esp_err_t ProvisioningServer::set_leak_latch(uint8_t reason)
{
    raii::Lock transaction(write_mutex_, std::try_to_lock);
    if (!transaction.owns_lock()) return ESP_ERR_TIMEOUT;
    return persist_leak_latch(store_, reason);
}

esp_err_t ProvisioningServer::set_valve_seized(bool seized)
{
    raii::Lock transaction(write_mutex_, std::try_to_lock);
    if (!transaction.owns_lock()) return ESP_ERR_TIMEOUT;
    return persist_valve_seized(store_, seized);
}

}  // namespace watercontrol
