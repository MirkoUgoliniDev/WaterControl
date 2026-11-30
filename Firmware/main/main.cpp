// WaterControl -- ESP32-S3
//
// Contatore ultrasonico Panda PWM-S su Modbus RS485 + valvola motorizzata
// Caleffi 644248 a 3 punti, con protezione perdite e integrazione Home Assistant.
//
// CATENA DEGLI EVENTI
//
//   PandaMeter --(callback)--> LeakGuard --(evento)--> chiusura valvola + MQTT
//        |                                                     |
//        `--------------------- MQTT -------------------------'
//
//   Home Assistant --(comando MQTT)--> ValveActuator / LeakGuard
//
// Tutti gli oggetti hardware vivono in app_main: alla loro distruzione i rele'
// si diseccitano, i task si fermano e le periferiche si rilasciano. Non ci sono
// istanze globali con lifetime implicito.

#include <atomic>
#include <cstdio>
#include <memory>
#include <new>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "config_store.hpp"
#include "app_command_queue.hpp"
#include "control_config.hpp"
#include "control_interlock.hpp"
#include "ha_mqtt.hpp"
#include "leak_guard.hpp"
#include "meter_panda.hpp"
#include "ota_update.hpp"
#include "provisioning.hpp"
#include "status_led.hpp"
#include "valve_3point.hpp"
#include "wifi_manager.hpp"

namespace {

const char* TAG = "WaterControl";

// --- Mappa pin (docs/hardware.md) ---
constexpr gpio_num_t kValveDirGpio = GPIO_NUM_5;      // K1 SPDT selettore direzione
constexpr gpio_num_t kValveEnableGpio = GPIO_NUM_6;   // K2 SPST enable
constexpr gpio_num_t kValveAuxGpio = GPIO_NUM_7;      // micro ausiliario via optoisolatore
constexpr gpio_num_t kValveAuxComplementGpio = GPIO_NUM_8; // contatto complementare via U5
constexpr gpio_num_t kRs485TxGpio = GPIO_NUM_17;
constexpr gpio_num_t kRs485RxGpio = GPIO_NUM_18;
constexpr gpio_num_t kRs485DeReGpio = GPIO_NUM_NC;
// LED RGB WS2812B onboard della Waveshare ESP32-S3-DEV-KIT-N16R8-U: l'ingresso
// dati e' su GPIO 38 tramite R5 = 0 ohm (segnale RGB_CTRL). Su questa variante
// GPIO 48 NON comanda il LED, a differenza di altre DevKitC-1.
// Vedi docs/ESP32-S3/Waweshare/. Il GPIO 4 del LED discreto resta libero.
constexpr gpio_num_t kStatusLedGpio = GPIO_NUM_38;

// Contesto condiviso fra le callback. Vive quanto app_main: i componenti che ne
// ricevono il puntatore sono tutti distrutti prima dell'uscita.
using watercontrol::AppCommand;

struct AppContext {
    AppContext() = default;
    AppContext(const AppContext&) = delete;
    AppContext& operator=(const AppContext&) = delete;

    watercontrol::ValveActuator* valve = nullptr;
    watercontrol::LeakGuard* leak = nullptr;
    watercontrol::ControlInterlock* control = nullptr;
    watercontrol::StatusLed* led = nullptr;
    watercontrol::OtaUpdater* ota = nullptr;
    watercontrol::ProvisioningServer* provisioning = nullptr;
    std::unique_ptr<watercontrol::AppCommandQueue> commands;
    watercontrol::raii::Mutex command_gate;
    bool command_active = false;
    bool shutdown_reserved = false;
    bool shutting_down = false;
    bool services_ready = false;
    // Generazione dello stato: incrementata da chi cambia qualcosa, copiata nello
    // snapshot al momento della composizione. Un flag booleano consumato dal task
    // di telemetria si perdeva quando il cambiamento arrivava dopo che il task
    // aveva gia' prelevato lo snapshot precedente: azzerava il flag, pubblicava il
    // dato vecchio e il nuovo stato -- un allarme -- aspettava i 30 s del
    // rinfresco periodico. Con la generazione a bordo del dato, il confronto
    // avviene sempre fra cio' che si sta per pubblicare e cio' che e' gia' andato.
    std::atomic<uint32_t> change_seq{1};

    // Condizioni d'ambiente campionate dal task main e lette da update_led(),
    // che puo' essere chiamata da qualunque task. Sono atomiche perche' non c'e'
    // nulla da tenere coerente fra loro: ognuna e' un fatto indipendente, e una
    // lettura leggermente stantia al massimo ritarda il LED di un giro.
    std::atomic<bool> net_ok{false};           // Wi-Fi associato con IP
    std::atomic<bool> broker_ok{false};        // sessione MQTT attiva
    std::atomic<bool> provisioning_ap{false};  // AP di configurazione attivo
    std::atomic<bool> meter_ok{false};         // contatore che risponde
    std::atomic<bool> ota_busy{false};         // aggiornamento in corso

    // Persistenza differita di leak/enable. Solo il task main li tocca (in
    // execute_command e nel ciclo): nessun lock necessario. Il comando da Home
    // Assistant e' applicato subito al LeakGuard; la scrittura NVS, se trova il
    // portale a meta' di un /save (try-lock fallito), si ritenta ai giri
    // successivi invece di perdere il comando con HA che mostra lo stato
    // richiesto e il guard rimasto com'era.
    bool leak_persist_pending = false;
    bool leak_persist_value = false;
    // Same deferred persistence for leak/auto_close/set (lk_close).
    bool auto_close_persist_pending = false;
    bool auto_close_persist_value = false;

    // Rollback OTA deciso dal ciclo principale. Letto dalle callback del guard di
    // riavvio: con un rollback in corso i comandi pendenti non pongono il veto
    // (verranno comunque persi dal riavvio sul vecchio firmware), altrimenti un
    // flusso continuo di comandi -- ora accodati, non piu' scartati, durante la
    // prenotazione -- poteva rinviare il rollback a oltranza: il worker OTA non
    // applica alcun timeout del guard al rollback.
    std::atomic<bool> rollback_in_progress{false};

    // Esercizio periodico della valvola. Solo il task main li tocca (ciclo ed
    // execute_command, che gira nel main): nessun lock. 0 = disattivato.
    int64_t exercise_interval_us = 0;
    int64_t next_exercise_us = 0;
    // Esercizio accettato dalla valvola e non ancora concluso: il prossimo
    // appuntamento si decide dall'esito, non dall'accettazione (un esercizio
    // scartato o interrotto si ritenta presto, non fra 14 giorni).
    bool exercise_watch = false;
    bool exercise_seen_running = false;
    int64_t exercise_requested_us = 0;
};

// Dichiarato dopo i servizi: blocca comandi/reset prima dei loro distruttori.
struct AppShutdownGuard {
    AppContext& app;
    ~AppShutdownGuard()
    {
        watercontrol::raii::Lock lock(app.command_gate);
        app.shutting_down = true;
        app.services_ready = false;
        app.provisioning = nullptr;
    }
};

// Un cambiamento di stato da segnalare a Home Assistant.
inline void mark_changed(AppContext* app)
{
    app->change_seq.fetch_add(1, std::memory_order_release);
}

// Unico punto in cui si decide cosa mostra il LED, chiamabile da qualunque task.
// Prima le set() erano sparse fra avvio e callback, e nessuna riportava il LED a
// Ok quando la connessione riusciva: un dispositivo connesso e con la valvola
// ferma restava a "sto cercando la rete" finche' la valvola non si muoveva.
// Ricalcolando l'intero stato a ogni chiamata, quella classe di bug non si puo'
// piu' presentare: nessun percorso puo' dimenticare di aggiornare il LED.
//
// L'ordine e' di priorita' decrescente. In cima cio' che chiede un intervento,
// in mezzo cio' che e' transitorio, in fondo il riposo. ValveMoving sta sopra le
// condizioni di rete perche' e' il riscontro diretto a un comando appena dato e
// dura pochi secondi; sta sotto Alarm perche' durante una perdita conta l'allarme,
// non la manovra.
//
// Nessun lock e' tenuto attraverso un altro: state(), leak->state() e led->set()
// prendono e rilasciano il proprio mutex uno alla volta.
void update_led(AppContext* app)
{
    if (app->led == nullptr) return;

    using watercontrol::LeakState;
    using watercontrol::LedPattern;
    using watercontrol::ValveState;

    // Valvola assente = create() fallita: il dispositivo non puo' intervenire.
    const watercontrol::ValveSnapshot valve_snapshot = app->valve ? app->valve->snapshot()
        : watercontrol::ValveSnapshot{ValveState::Fault, watercontrol::ValveFeedback::Unavailable};
    const ValveState valve = valve_snapshot.state;
    const auto leak = app->leak ? app->leak->snapshot() : watercontrol::LeakSnapshot{};

    LedPattern pattern = LedPattern::Ok;
    if (valve == ValveState::Fault || valve_snapshot.feedback_fault) {
        pattern = LedPattern::Fault;
    } else if (leak.state == LeakState::Alarm || leak.reason != watercontrol::LeakReason::None) {
        pattern = LedPattern::Alarm;
    } else if (valve_snapshot.seized) {
        // Una valvola che non si muove all'esercizio e' un guasto da mostrare,
        // ma sotto un allarme perdita in corso: e' una diagnosi di manutenzione.
        pattern = LedPattern::Fault;
    } else if (valve == ValveState::Opening || valve == ValveState::Closing) {
        pattern = LedPattern::ValveMoving;
    } else if (app->ota_busy.load(std::memory_order_relaxed)) {
        pattern = LedPattern::Updating;
    } else if (!app->meter_ok.load(std::memory_order_relaxed)) {
        pattern = LedPattern::MeterLost;
    } else if (app->provisioning_ap.load(std::memory_order_relaxed)) {
        pattern = LedPattern::Provisioning;
    } else if (!app->net_ok.load(std::memory_order_relaxed)) {
        pattern = LedPattern::Connecting;
    } else if (!app->broker_ok.load(std::memory_order_relaxed)) {
        pattern = LedPattern::Offline;
    }
    app->led->set(pattern);
}

// --- Telemetria fuori dal task principale ---
//
// Ogni esp_mqtt_client_enqueue() prende MQTT_API_LOCK, che il task MQTT tiene
// durante le scritture su socket e il dispatch degli eventi (la poll di lettura
// avviene fuori lock), con attesa illimitata (portMAX_DELAY). Pubblicare dal task
// principale significava fermare leak.tick(), la coda comandi e la verifica OTA
// per l'intero timeout di rete: con una TCP semi-aperta la protezione perdite
// restava sospesa per decine di secondi. Qui il task principale deposita soltanto
// uno snapshot di valori gia' pronti e prosegue; se qualcuno resta appeso al lock
// e' il task di telemetria, che non ha compiti di sicurezza.
//
// Lo snapshot contiene solo scalari e puntatori a letterali statici (to_string):
// nessun riferimento a oggetti la cui vita dipenda dal task principale.
struct TelemetrySnapshot {
    uint32_t seq = 0;  // generazione di AppContext al momento della composizione
    const char* leak_state = "idle";
    const char* leak_reason = "none";
    float leak_volume_m3 = 0.0f;
    uint32_t leak_seconds = 0;
    bool leak_enabled = false;
    bool leak_auto_close = false;
    const char* valve_state = "unknown";
    const char* valve_feedback = "unavailable";
    bool valve_feedback_fault = false;
    const char* valve_exercise = "never";
    bool valve_seized = false;
    bool meter_available = false;
    watercontrol::MeterValues meter{};
    uint32_t meter_errors = 0;
    uint32_t uptime_s = 0;
    bool has_ota = false;
    const char* ota_state = "idle";
    int ota_progress = 0;
    char ota_latest[watercontrol::OtaUpdater::kVersionLen] = {};
};

class TelemetryPublisher {
public:
    TelemetryPublisher() = default;
    ~TelemetryPublisher() { stop(); }

    TelemetryPublisher(const TelemetryPublisher&) = delete;
    TelemetryPublisher& operator=(const TelemetryPublisher&) = delete;

    bool start()
    {
        if (mailbox_ || task_) return false;
        mailbox_ = xQueueCreate(1, sizeof(TelemetrySnapshot));
        if (mailbox_ == nullptr || !exited_.valid()) return false;
        running_ = true;
        if (xTaskCreate(&TelemetryPublisher::trampoline, "telemetry", kTaskStack, this,
                        kTaskPriority, &task_) != pdPASS) {
            running_ = false;
            task_ = nullptr;
            return false;
        }
        return true;
    }

    // Il client resta di proprieta' di app_main: qui ne circola solo il puntatore,
    // pubblicato dopo la costruzione e mai distrutto prima del task.
    void set_client(watercontrol::HaMqtt* mqtt) { client_.store(mqtt, std::memory_order_release); }

    // Non blocca mai: se il consumatore e' indietro, il dato vecchio viene
    // sovrascritto da quello nuovo, che e' esattamente il comportamento voluto.
    void post(const TelemetrySnapshot& snapshot)
    {
        if (mailbox_ != nullptr) xQueueOverwrite(mailbox_, &snapshot);
    }

private:
    // 6144: la catena take_snapshot_request -> publish_discovery ->
    // publish_sensor_discovery (options[384]) -> publish_entity (t[160]) ->
    // esp_mqtt_client_enqueue, piu' publish_float con vfprintf in virgola
    // mobile (~1-1,5 KB di newlib), stimava 2,5-3,2 KB di picco: con 4096 il
    // margine era sotto 1 KB, protetto solo dal canary. Il task logga il minimo
    // di stack libero dopo la prima pubblicazione completa.
    static constexpr uint32_t kTaskStack = 6144;
    static constexpr UBaseType_t kTaskPriority = 4;

    static void trampoline(void* arg) { static_cast<TelemetryPublisher*>(arg)->run(); }

    void run()
    {
        TelemetrySnapshot snapshot;
        bool have_snapshot = false;
        int64_t next_attempt = 0;
        int64_t next_full_snapshot = 0;
        uint32_t published_seq = 0;   // 0 non e' mai una generazione valida
        bool retry_publish = false;   // una pubblicazione fallita si ritenta subito
        bool stack_reported = false;

        while (running_) {
            TelemetrySnapshot incoming;
            if (xQueueReceive(mailbox_, &incoming, pdMS_TO_TICKS(250)) == pdTRUE) {
                snapshot = incoming;
                have_snapshot = true;
            }
            if (!have_snapshot) continue;

            auto* mqtt = client_.load(std::memory_order_acquire);
            if (mqtt == nullptr || !mqtt->connected()) continue;

            const int64_t now = esp_timer_get_time();
            if (now < next_attempt) continue;
            next_attempt = now + 1000000;

            const bool refresh = mqtt->take_snapshot_request();
            const bool changed = snapshot.seq != published_seq;
            if (!refresh && !changed && !retry_publish && now < next_full_snapshot) continue;

            // Lo stato della valvola per primo: e' il riscontro a un comando appena
            // dato e non deve accodarsi dietro la telemetria del contatore.
            bool ok = mqtt->publish_valve_state(snapshot.valve_state);
            ok = mqtt->publish_valve_feedback(snapshot.valve_feedback, snapshot.valve_feedback_fault) && ok;
            ok = mqtt->publish_valve_exercise(snapshot.valve_exercise, snapshot.valve_seized) && ok;
            ok = mqtt->publish_leak(snapshot.leak_state, snapshot.leak_reason,
                                    snapshot.leak_volume_m3, snapshot.leak_seconds) && ok;
            ok = mqtt->publish_leak_enabled(snapshot.leak_enabled) && ok;
            ok = mqtt->publish_leak_auto_close(snapshot.leak_auto_close) && ok;
            // La disponibilita' del contatore PRIMA dei suoi valori: pubblicata dopo,
            // a ogni riconnessione i 12 sensori restavano "unavailable" in Home
            // Assistant per tutta la durata della raffica precedente.
            ok = mqtt->publish_meter_available(snapshot.meter_available) && ok;
            if (snapshot.meter_available) ok = mqtt->publish_meter(snapshot.meter) && ok;
            // Le metriche di memoria si leggono qui, al momento della pubblicazione:
            // sono globali e piu' fresche che nello snapshot.
            ok = mqtt->publish_diagnostics(
                     snapshot.meter_errors, snapshot.uptime_s, esp_get_free_heap_size(),
                     static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
                     static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL))) && ok;
            if (snapshot.has_ota) {
                ok = mqtt->publish_ota(watercontrol::OtaUpdater::running_version(),
                                       snapshot.ota_latest, snapshot.ota_state,
                                       snapshot.ota_progress) && ok;
            }
            // La generazione avanza solo a pubblicazione riuscita: finche' non lo
            // e', lo snapshot resta "non pubblicato" e si ritenta al giro dopo.
            retry_publish = !ok;
            if (ok) published_seq = snapshot.seq;
            next_full_snapshot = now + 30000000;
            if (ok && refresh && !stack_reported) {
                // Dopo una discovery completa: e' il percorso piu' profondo del task.
                stack_reported = true;
                ESP_LOGI(TAG, "stack libero minimo del task telemetria: %u byte",
                         static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)));
            }
        }

        exited_.give();
        watercontrol::raii::task_exit_park();
    }

    void stop()
    {
        if (task_ != nullptr) {
            running_ = false;
            // Il worker possiede riferimenti a this e al client MQTT: uscire
            // dal distruttore dopo un timeout libererebbe memoria ancora in uso.
            // Il timeout serve solo alla diagnosi; il rilascio richiede il join.
            if (!watercontrol::raii::task_join(task_, exited_, pdMS_TO_TICKS(5000))) {
                ESP_LOGW(TAG, "arresto telemetria in attesa del task MQTT");
                watercontrol::raii::task_join(task_, exited_);
            }
        }
        if (mailbox_ != nullptr) {
            vQueueDelete(mailbox_);
            mailbox_ = nullptr;
        }
    }

    QueueHandle_t mailbox_ = nullptr;
    std::atomic<watercontrol::HaMqtt*> client_{nullptr};
    TaskHandle_t task_ = nullptr;
    std::atomic<bool> running_{false};
    watercontrol::raii::BinarySemaphore exited_;
};

// I callback di sicurezza non eseguono I/O MQTT, neppure accodamenti di rete.
void on_meter_reading(const watercontrol::MeterReading& reading, void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);
    app->control->update(reading);
    mark_changed(app);
}

void on_leak_event(const watercontrol::LeakEvent& event, void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);

    // La callback e' invocata fuori dal mutex di LeakGuard (deve esserlo: chiude
    // la valvola, che prende un altro lock), quindi fra raise() e questo punto un
    // altro task puo' aver gia' fatto acknowledge(). Senza questo controllo la
    // chiusura partiva lo stesso: l'utente dava l'ok e vedeva l'acqua chiudersi
    // subito dopo, con il LED tornato verde perche' lo stato era gia' Idle.
    if (event.auto_close_requested && app->valve != nullptr) {
        if (app->leak != nullptr && !app->leak->alarm_pending(event.seq)) {
            ESP_LOGW(TAG, "chiusura non eseguita: allarme gia' riconosciuto");
        } else {
            // Un allarme sopravvenuto dopo la guard OTA deve ancora poter
            // chiudere. commit_reboot ricontrolla l'allarme sotto l'interlock.
            app->valve->cancel_reboot();
            const esp_err_t err = app->valve->close(true);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "chiusura allarme rifiutata: %s", esp_err_to_name(err));
            }
        }
    }
    // Lo stato del LeakGuard e' gia' Alarm quando la callback parte, quindi
    // update_led() lo vede senza bisogno di passarglielo.
    update_led(app);
    mark_changed(app);
    ESP_LOGE(TAG, "ALLARME PERDITA: %s", watercontrol::to_string(event.reason));
}

void on_valve_state(watercontrol::ValveState, void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);
    mark_changed(app);
    update_led(app);
}

void on_ota_state(watercontrol::OtaState, int, void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);
    // Callback concorrenti possono arrivare fuori ordine. Lo stato del LED
    // viene campionato dal solo main, insieme allo snapshot OTA coerente.
    mark_changed(app);
}

bool safe_to_reboot(void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);
    watercontrol::raii::Lock lock(app->command_gate);
    if (app->shutting_down || !app->services_ready) return false;

    // Con un allarme perdita in corso non si riavvia. Il guard nasce per non
    // interrompere una manovra della valvola, ma il criterio era troppo stretto:
    // proteggeva il motore, non l'acqua. L'allarme agganciato e' persistito in
    // NVS (kLeakLatchKey) e ripristinato all'avvio, ma la scrittura segue
    // l'allarme di un giro del ciclo: un riavvio volontario non deve correre
    // quel rischio, ne' interrompere una chiusura di emergenza.
    //
    // Un allarme si risolve con un acknowledge, quindi questo non blocca gli
    // aggiornamenti in modo indefinito senza che nessuno se ne accorga: lo stato
    // e' pubblicato su MQTT e mostrato dal LED.
    if (app->leak != nullptr && app->leak->alarm_latched()) {
        ESP_LOGW(TAG, "riavvio rimandato: allarme perdita in corso");
        return false;
    }

    if (app->command_active) return false;
    const bool rollback = app->rollback_in_progress.load(std::memory_order_relaxed);
    if (!rollback && app->commands && app->commands->pending()) return false;
    if (app->control && !app->control->prepare_reboot()) return false;
    app->shutdown_reserved = true;
    return true;
}

void cancel_reboot(void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);
    watercontrol::raii::Lock lock(app->command_gate);
    app->shutdown_reserved = false;
    if (app->control) app->control->cancel_reboot();
}

esp_err_t commit_reboot(bool rollback, void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);
    watercontrol::raii::Lock lock(app->command_gate);
    if (app->shutting_down || !app->services_ready) return ESP_ERR_INVALID_STATE;
    if (app->command_active) return ESP_ERR_INVALID_STATE;
    if (!rollback && app->commands && app->commands->pending()) return ESP_ERR_INVALID_STATE;
    if (!app->control) return ESP_ERR_INVALID_STATE;
    const auto restart = [app, rollback]() -> esp_err_t {
        return app->control->commit_reboot([rollback]() -> esp_err_t {
            if (rollback) return esp_ota_mark_app_invalid_rollback_and_reboot();
            esp_restart();
            return ESP_FAIL; // esp_restart non ritorna sul dispositivo
        });
    };
    if (!app->provisioning) return restart();
    esp_err_t result = ESP_ERR_INVALID_STATE;
    app->provisioning->with_restart_barrier([&] { result = restart(); return true; });
    return result;
}

void on_ha_command(watercontrol::HaCommand command, const watercontrol::HaCommandArgs& args, void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);
    watercontrol::raii::Lock lock(app->command_gate);

    // Il rifiuto va detto. Prima si usciva in silenzio: un CLOSE appena premuto
    // dall'utente spariva senza una riga di log mentre i topic retained
    // continuavano a mostrare lo stato precedente, quindi da Home Assistant il
    // comando sembrava semplicemente non aver avuto effetto.
    if (app->shutting_down) {
        ESP_LOGW(TAG, "comando %s scartato: arresto in corso",
                 watercontrol::to_string(command));
        return;
    }
    // Con il riavvio prenotato il comando NON si scarta: si accoda. Il drenaggio
    // e' sospeso finche' la prenotazione dura, e commit_reboot() rifiuta il reset
    // con comandi pendenti, quindi il guard viene annullato, il comando eseguito
    // al giro dopo e il riavvio richiesto di nuovo. Prima, se il commit falliva
    // (barriera del portale occupata, allarme sopraggiunto) la prenotazione
    // cadeva e il dispositivo proseguiva, ma i comandi arrivati nella finestra
    // erano gia' persi.
    if (app->shutdown_reserved) {
        ESP_LOGW(TAG, "comando %s accodato: riavvio prenotato, verra' eseguito prima",
                 watercontrol::to_string(command));
    }

    const AppCommand message{command, args};
    // A separate coalesced valve target cannot be evicted by OTA traffic.
    // Auxiliary overflow rejects the new request and preserves accepted order.
    if (!app->commands || !app->commands->push(message)) {
        ESP_LOGE(TAG, "coda comandi piena: comando %s rifiutato",
                 watercontrol::to_string(command));
    }
}

// Comando arrivato da Home Assistant.
void execute_command(watercontrol::HaCommand command, const watercontrol::HaCommandArgs& args,
                   void* ctx)
{
    auto* app = static_cast<AppContext*>(ctx);
    using watercontrol::HaCommand;

    esp_err_t result = ESP_OK;
    mark_changed(app);
    switch (command) {
        case HaCommand::ValveOpen:
            // Controllo allarme e comando sono una sola operazione rispetto
            // a update/tick: nessuna chiusura di sicurezza puo' essere sorpassata.
            result = app->control ? app->control->open() : ESP_ERR_INVALID_STATE;
            break;

        case HaCommand::ValveClose:
            result = app->control ? app->control->close() : ESP_ERR_INVALID_STATE;
            break;

        case HaCommand::ValveResetFault: {
            // Serialize recovery with shutdown reservation as well as leak/valve work.
            watercontrol::raii::Lock lock(app->command_gate);
            result = !app->shutdown_reserved && !app->shutting_down && app->control
                ? app->control->reset_valve_fault() : ESP_ERR_INVALID_STATE;
            break;
        }

        case HaCommand::ValveExercise:
            // Esercizio su richiesta: le condizioni (valvola aperta e ferma,
            // feedback sano, nessun allarme) le verificano interlock e valvola.
            result = app->control ? app->control->exercise_valve() : ESP_ERR_INVALID_STATE;
            if (result == ESP_OK) {
                // L'esito decide il prossimo appuntamento (vedi exercise_watch).
                app->exercise_watch = true;
                app->exercise_seen_running = false;
                app->exercise_requested_us = esp_timer_get_time();
            }
            break;

        case HaCommand::LeakAcknowledge:
            if (app->leak != nullptr) {
                app->control->acknowledge();
                // Non si forza Ok: dopo l'acknowledge il LED deve dire la verita'
                // successiva, che puo' benissimo essere "contatore muto".
                update_led(app);
            }
            break;

        case HaCommand::LeakEnable:
        case HaCommand::LeakDisable:
            if (app->leak != nullptr) {
                const bool enabled = command == HaCommand::LeakEnable;
                // Prima il guard: lo stato che Home Assistant vede e' quello del
                // LeakGuard, e deve seguire il comando subito. La persistenza
                // viene dopo e, se il portale tiene il lock di scrittura per un
                // /save, si ritenta dal ciclo principale invece di perdere tutto.
                app->control->set_enabled(enabled);
                result = app->provisioning ? app->provisioning->set_leak_enabled(enabled) : ESP_ERR_INVALID_STATE;
                if (result == ESP_ERR_TIMEOUT) {
                    app->leak_persist_pending = true;
                    app->leak_persist_value = enabled;
                    ESP_LOGW(TAG, "leak/enable=%d applicato, salvataggio rinviato: portale occupato", enabled ? 1 : 0);
                    result = ESP_OK;
                } else {
                    app->leak_persist_pending = false;
                }
            }
            break;

        case HaCommand::LeakAutoCloseOn:
        case HaCommand::LeakAutoCloseOff:
            if (app->leak != nullptr) {
                // Same order as leak/enable: guard first, NVS after. An alarm
                // already latched is not acted upon (see set_auto_close()).
                const bool auto_close = command == HaCommand::LeakAutoCloseOn;
                app->control->set_auto_close(auto_close);
                result = app->provisioning ? app->provisioning->set_leak_auto_close(auto_close)
                                           : ESP_ERR_INVALID_STATE;
                if (result == ESP_ERR_TIMEOUT) {
                    app->auto_close_persist_pending = true;
                    app->auto_close_persist_value = auto_close;
                    ESP_LOGW(TAG, "leak/auto_close=%d applicato, salvataggio rinviato: portale occupato",
                             auto_close ? 1 : 0);
                    result = ESP_OK;
                } else {
                    app->auto_close_persist_pending = false;
                }
            }
            break;

        case HaCommand::OtaInstall:
            result = app->ota ? app->ota->install_latest() : ESP_ERR_INVALID_STATE;
            break;

        case HaCommand::OtaCheck:
            result = app->ota ? app->ota->check_manifest() : ESP_ERR_INVALID_STATE;
            break;

        case HaCommand::OtaFromUrl:
            result = app->ota ? app->ota->start_from_url(args.url) : ESP_ERR_INVALID_STATE;
            break;

        case HaCommand::OtaConfirm:
            // Via d'uscita manuale dal rollback: se il contatore e' guasto o
            // scollegato il criterio automatico non potra' mai essere
            // soddisfatto, e senza questo comando ogni aggiornamento verrebbe
            // respinto anche se il firmware e' corretto.
            if (app->ota != nullptr) {
                ESP_LOGW(TAG, "conferma manuale dell'immagine richiesta da Home Assistant");
                result = app->ota->confirm_running_image();
            }
            break;
    }
    if (result != ESP_OK) ESP_LOGW(TAG, "comando %s fallito: %s", watercontrol::to_string(command), esp_err_to_name(result));
}

// Allocazione fallita all'avvio, prima del ciclo di controllo. Uscire da
// app_main lasciava il dispositivo acceso ma inerte (nessuna protezione, nessun
// watchdog ancora iscritto) fino a un ciclo di alimentazione. La valvola e'
// ferma: non e' ancora stata comandata. Un'immagine in verifica, non
// confermata, torna indietro al riavvio.
[[noreturn]] void restart_after_boot_failure()
{
    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
}

}  // namespace

extern "C" void app_main(void)
{
    using namespace watercontrol;

    ESP_LOGI(TAG, "avvio WaterControl ESP32-S3");
    // ESP-IDF 6.1 non espone CONFIG_ESP_MAIN_TASK_PRIORITY: assegnarla nei
    // defaults veniva ignorato e lasciava il ciclo di sicurezza a priorita' 1.
    constexpr UBaseType_t kSafetyTaskPriority = 6;
    static_assert(kSafetyTaskPriority < configMAX_PRIORITIES);
    vTaskPrioritySet(nullptr, kSafetyTaskPriority);

    // --- LED per primo: da qui in poi qualunque fase e' visibile ---
    StatusLedConfig led_cfg;
    led_cfg.gpio = kStatusLedGpio;
    auto led = StatusLed::create(led_cfg);
    if (led) {
        led->set(LedPattern::Boot);
    }

    // --- configurazione ---
    if (ConfigStore::init_flash() != ESP_OK) {
        ESP_LOGE(TAG, "inizializzazione NVS fallita, si prosegue con i default");
    }

    auto store = ConfigStore::open();
    WaterControlSettings settings;
    esp_err_t identity_err;
    if (store) {
        identity_err = settings.load(*store);
    } else {
        identity_err = settings.initialize_identity();
        ESP_LOGE(TAG, "NVS non disponibile: configurazione non persistente");
    }
    if (identity_err != ESP_OK) {
        ESP_LOGE(TAG, "MAC non disponibile: servizi di rete disabilitati, controllo locale attivo");
    }
    settings.log();
    const WaterControlSettings boot_settings = settings;

    // --- ORDINE DI DICHIARAZIONE: e' un vincolo, non uno stile ---
    // I distruttori girano in ordine inverso, e il task di ogni componente puo'
    // invocare le proprie callback fino a che il suo distruttore non l'ha
    // fermato. Deve quindi valere: meter distrutto prima di leak/valve/led (la
    // sua callback li usa), valve prima di app/leak (on_valve_state legge
    // entrambi), led per ultimo. Da cui: led, leak, app, valve, control, meter,
    // servizi di rete. Il contatore non usa i servizi di rete nelle callback.
    // Spostare una di queste dichiarazioni introduce una use-after-free
    // silenziosa lungo un percorso di uscita anticipata da app_main.

    // Un'unica configurazione contatore determina anche la finestra di silenzio.
    MeterConfig meter_cfg;
    meter_cfg.tx_gpio = kRs485TxGpio;
    meter_cfg.rx_gpio = kRs485RxGpio;
    meter_cfg.de_re_gpio = kRs485DeReGpio;
    meter_cfg.slave_addr = boot_settings.meter_slave_addr;
    meter_cfg.baud = boot_settings.meter_baud;
    // Il Panda conosce solo 2400 8E1 (fabbrica) e 9600 8N1 (manuale, "Modbus Baud
    // rate Setup"): con la parita' pari fissa, un contatore portato a 9600
    // risultava muto. Il portale espone solo il baud, la parita' ne discende.
    meter_cfg.parity = meter_cfg.baud == 9600 ? UART_PARITY_DISABLE : UART_PARITY_EVEN;
    meter_cfg.poll_ms = boot_settings.meter_poll_ms;
    meter_cfg.sanitize();

    // --- protezione perdite ---
    LeakGuardConfig leak_cfg;
    leak_cfg.enabled = settings.leak_guard_enabled;
    leak_cfg.flow_threshold_m3h = settings.leak_flow_threshold;
    leak_cfg.continuous_minutes = settings.leak_continuous_min;
    leak_cfg.volume_limit_m3 = settings.leak_volume_limit;
    leak_cfg.auto_close = settings.leak_auto_close;
    leak_cfg.meter_silence_s = meter_silence_seconds(meter_cfg);
    LeakGuard leak(leak_cfg);
    if (!leak.valid()) {
        ESP_LOGE(TAG, "mutex della protezione perdite non allocato: memoria esaurita");
        restart_after_boot_failure();
    }

    AppContext app;
    app.commands.reset(new (std::nothrow) AppCommandQueue());
    if (!app.commands || !app.command_gate.valid()) {
        ESP_LOGE(TAG, "impossibile creare coda comandi");
        restart_after_boot_failure();
    }
    app.leak = &leak;
    app.led = led.get();

    // --- valvola: prima della rete, e' la funzione di sicurezza ---
    ValveConfig valve_cfg;
    valve_cfg.dir_gpio = kValveDirGpio;
    valve_cfg.enable_gpio = kValveEnableGpio;
    valve_cfg.aux_gpio = kValveAuxGpio;
    valve_cfg.aux_complement_gpio = kValveAuxComplementGpio;
    valve_cfg.travel_ms = 10000;  // Caleffi 644248
    auto valve = ValveActuator::create(valve_cfg);
    if (!valve) {
        ESP_LOGE(TAG, "valvola non inizializzata: il dispositivo non puo' intervenire");
        if (led) led->set(LedPattern::Fault);
    }
    app.valve = valve.get();
    // Primo esercizio un intervallo dopo l'avvio. Il dispositivo non ha
    // orologio: un riavvio fa ripartire il conteggio (il pulsante in Home
    // Assistant resta disponibile per eseguirlo subito).
    app.exercise_interval_us = static_cast<int64_t>(boot_settings.valve_exercise_days) * 86400LL * 1000000LL;
    // Valvola bloccata prima del riavvio: la segnalazione resta finche' una
    // manovra non prova il movimento.
    uint32_t persisted_seized = store ? store->get_u32(kValveSeizedKey, 0) : 0;
    if (persisted_seized != 0) {
        persisted_seized = 1;
        if (valve) valve->restore_seized();
        ESP_LOGE(TAG, "valvola segnalata come bloccata prima del riavvio: da verificare");
    }
    app.next_exercise_us = esp_timer_get_time() + app.exercise_interval_us;
    ControlInterlock control(leak, valve.get());
    if (!control.valid()) {
        ESP_LOGE(TAG, "mutex comandi di sicurezza non allocato");
        restart_after_boot_failure();
    }
    app.control = &control;

    leak.set_callback(&on_leak_event, &app);
    if (valve) {
        valve->set_state_callback(&on_valve_state, &app);
    }

    // --- allarme perdita sopravvissuto a un reset ---
    // Prima del primo tick, del contatore e di valve_open_on_boot: un black-out,
    // un brownout o un panic dopo l'allarme non devono cancellarlo. Con la
    // chiusura automatica configurata si ripete la chiusura forzata: il reset
    // puo' essere arrivato a meta' corsa, e la chiusura e' la direzione sicura.
    uint32_t persisted_latch = store ? store->get_u32(kLeakLatchKey, 0) : 0;
    const auto restored = static_cast<LeakReason>(persisted_latch);
    if (restored == LeakReason::ContinuousFlow || restored == LeakReason::VolumeLimit) {
        leak.restore_alarm(restored);
        ESP_LOGE(TAG, "allarme perdita %s ancora da riconoscere (precedente al riavvio)",
                 watercontrol::to_string(restored));
        if (valve && leak_cfg.auto_close) {
            const esp_err_t err = valve->close(true);
            if (err != ESP_OK) ESP_LOGE(TAG, "chiusura all'avvio rifiutata: %s", esp_err_to_name(err));
        }
        update_led(&app);
    } else if (persisted_latch != 0) {
        ESP_LOGW(TAG, "chiave %s con valore %lu non valido: ignorata", kLeakLatchKey,
                 static_cast<unsigned long>(persisted_latch));
        persisted_latch = UINT32_MAX;  // forza la cancellazione dal ciclo principale
    }

    // Avviare la protezione locale prima dei servizi di rete: un router assente
    // non deve ritardare il primo campione o la finestra di silenzio.
    control.tick(esp_timer_get_time());
    auto meter = PandaMeter::create(meter_cfg, &on_meter_reading, &app);
    if (!meter) {
        ESP_LOGE(TAG, "contatore non inizializzato: sorveglianza senza letture");
    }

    // --- Wi-Fi ---
    if (led) led->set(LedPattern::Connecting);

    WifiManagerConfig wifi_cfg;
    std::snprintf(wifi_cfg.ssid, sizeof(wifi_cfg.ssid), "%.*s", static_cast<int>(sizeof(wifi_cfg.ssid) - 1), settings.wifi_ssid);
    std::snprintf(wifi_cfg.password, sizeof(wifi_cfg.password), "%.*s", static_cast<int>(sizeof(wifi_cfg.password) - 1), settings.wifi_password);
    std::snprintf(wifi_cfg.hostname, sizeof(wifi_cfg.hostname), "%.*s", static_cast<int>(sizeof(wifi_cfg.hostname) - 1), settings.device_id);
    // DNS hostnames use a hyphen; MQTT retains the stable watercontrol_<MAC> ID.
    for (char* p = wifi_cfg.hostname; *p; ++p) if (*p == '_') *p = '-';
    if (identity_err == ESP_OK) {
        constexpr size_t kIdentityPrefix = sizeof("watercontrol_") - 1;
        // Suffisso = 12 cifre esadecimali del MAC: 19 + 12 = 31 caratteri SSID.
        std::snprintf(wifi_cfg.ap_ssid, sizeof(wifi_cfg.ap_ssid), "WaterControl-Setup-%.12s",
                      settings.device_id + kIdentityPrefix);
    }
    auto wifi = identity_err == ESP_OK ? WifiManager::create(wifi_cfg) : nullptr;

    // La connessione prosegue sugli eventi SDK. Il main entra nel ciclo di
    // sicurezza senza attendere DHCP; MQTT nasce quando lo stato diventa Connected.

    // --- aggiornamento firmware ---
    // Creato sempre, anche offline: l'upload dal browser e' proprio la via da
    // usare quando la rete non c'e'.
    OtaConfig ota_cfg;
    std::snprintf(ota_cfg.manifest_url, sizeof(ota_cfg.manifest_url), "%s",
                  settings.ota_manifest_url);
    auto ota = OtaUpdater::create(ota_cfg);
    if (ota) {
        app.ota = ota.get();
        ota->set_state_callback(&on_ota_state, &app);
        ota->set_reboot_guard(&safe_to_reboot, &app, &cancel_reboot, &commit_reboot);
    }

    // --- server di configurazione ---
    // Attivo anche da connessi: e' la via di aggiornamento di riserva e la
    // pagina /status torna comoda in diagnostica.
    std::unique_ptr<ProvisioningServer> provisioning;
    if (store) {
        if (wifi && wifi->provisioning()) {
            if (led) led->set(LedPattern::Provisioning);
            ESP_LOGW(TAG,
                     "modalita' configurazione: collegarsi all'AP e aprire http://192.168.4.1");
        }
        provisioning = ProvisioningServer::create(*store, settings, ota.get());
        { raii::Lock lock(app.command_gate); app.provisioning = provisioning.get(); }
    }

    // Il client puo' nascere anche dopo una connessione Wi-Fi tardiva.
    std::unique_ptr<HaMqtt> mqtt;
    HaMqttConfig mqtt_cfg;
    static_assert(sizeof(mqtt_cfg.device_name) == sizeof(boot_settings.device_name));
    std::snprintf(mqtt_cfg.device_name, sizeof(mqtt_cfg.device_name), "%s", boot_settings.device_name);
    std::snprintf(mqtt_cfg.uri, sizeof(mqtt_cfg.uri), "%s", boot_settings.mqtt_uri);
    std::snprintf(mqtt_cfg.username, sizeof(mqtt_cfg.username), "%s", boot_settings.mqtt_user);
    std::snprintf(mqtt_cfg.password, sizeof(mqtt_cfg.password), "%s", boot_settings.mqtt_password);
    const bool mqtt_config_valid = HaMqtt::valid_device_id(boot_settings.device_id);
    if (mqtt_config_valid) {
        std::snprintf(mqtt_cfg.device_id, sizeof(mqtt_cfg.device_id), "%.*s",
                      static_cast<int>(sizeof(mqtt_cfg.device_id) - 1), boot_settings.device_id);
    } else {
        ESP_LOGE(TAG, "Device ID non valido: correggerlo nel portale prima di avviare MQTT");
    }

    // --- stato iniziale della valvola ---
    if (valve && boot_settings.valve_open_on_boot) {
        if (leak.alarm_latched()) {
            ESP_LOGW(TAG, "apertura all'avvio non eseguita: allarme perdita da riconoscere");
        } else {
            ESP_LOGI(TAG, "apertura valvola all'avvio come da configurazione");
            control.open();
        }
    }

    // La pubblicazione MQTT vive in un task suo: vedi TelemetryPublisher.
    TelemetryPublisher telemetry;
    if (!telemetry.start()) {
        ESP_LOGE(TAG, "telemetria non disponibile: la protezione locale resta attiva");
    }
    AppShutdownGuard shutdown_guard{app};
    { raii::Lock lock(app.command_gate); app.services_ready = true; }

    // Il ciclo che segue e' l'unico posto in cui girano il drenaggio dei
    // comandi, leak.tick() e la verifica OTA: se si ferma, il dispositivo smette
    // di sorvegliare senza dirlo a nessuno. Da qui in poi e' sotto watchdog.
    const bool watchdog_registered = esp_task_wdt_add(nullptr) == ESP_OK;
    if (!watchdog_registered) {
        ESP_LOGW(TAG, "task watchdog non disponibile: ciclo di sicurezza non sorvegliato");
    }

    int64_t verification_start = esp_timer_get_time();
    int64_t next_mqtt_try = 0;
    int64_t last_verify_check = 0;
    // pending_verify() legge otadata dalla flash (mmap: cache congelata su
    // entrambi i core e allocazioni in DRAM interna). Valutata a ogni giro da
    // 250 ms, lo faceva 4 volte al secondo per tutta la vita del dispositivo.
    // Un'immagine confermata non torna mai in verifica durante l'esecuzione.
    bool image_confirmed = false;
    bool rollback_requested = false;
    bool last_meter_available = false;
    // Inizio dell'ultimo periodo di quiete (contatore presente, acqua ferma).
    int64_t quiet_since = esp_timer_get_time();
    OtaState last_ota_state = OtaState::Idle;
    int last_ota_progress = -1;

    while (true) {
        if (watchdog_registered) esp_task_wdt_reset();

        const int64_t now = esp_timer_get_time();
        const bool network = wifi && wifi->state() == WifiState::Connected;
        if (!mqtt && network && mqtt_config_valid && now >= next_mqtt_try) {
            next_mqtt_try = now + 5000000;
            mqtt = HaMqtt::create(mqtt_cfg);
            if (mqtt) {
                mqtt->set_command_callback(&on_ha_command, &app);
                telemetry.set_client(mqtt.get());
            }
        }

        AppCommand message;
        // Limite per ciclo: una raffica MQTT non affama protezione e verifica OTA.
        for (size_t i = 0; i < AppCommandQueue::kMaxPending; ++i) {
            {
                raii::Lock lock(app.command_gate);
                if (app.shutdown_reserved || !app.commands->pop(message)) break;
                app.command_active = true;
            }
            execute_command(message.command, message.args, &app);
            { raii::Lock lock(app.command_gate); app.command_active = false; }
        }

        control.tick(now);

        // Allarme di perdita agganciato -> NVS, per ritrovarlo dopo un reset non
        // pianificato. Scritto solo ai cambi; finestra di ~250 ms accettata.
        {
            const LeakReason reason = leak.alarm_latched() ? leak.reason() : LeakReason::None;
            const uint32_t wanted = (reason == LeakReason::ContinuousFlow ||
                                     reason == LeakReason::VolumeLimit)
                                        ? static_cast<uint32_t>(reason) : 0;
            if (wanted != persisted_latch && store) {
                const esp_err_t err = app.provisioning
                    ? app.provisioning->set_leak_latch(static_cast<uint8_t>(wanted))
                    : persist_leak_latch(*store, static_cast<uint8_t>(wanted));
                if (err == ESP_OK) {
                    persisted_latch = wanted;
                    ESP_LOGI(TAG, "allarme perdita %s", wanted ? "salvato in NVS" : "rimosso da NVS");
                } else if (err != ESP_ERR_TIMEOUT) {
                    persisted_latch = wanted;  // niente tentativi a 4 Hz
                    ESP_LOGE(TAG, "salvataggio allarme perdita fallito: %s", esp_err_to_name(err));
                }
            }
        }

        // Valvola bloccata -> NVS, come l'allarme perdita: solo ai cambi.
        if (valve && store) {
            const uint32_t wanted = valve->snapshot().seized ? 1 : 0;
            if (wanted != persisted_seized) {
                const esp_err_t err = app.provisioning
                    ? app.provisioning->set_valve_seized(wanted != 0)
                    : persist_valve_seized(*store, wanted != 0);
                if (err == ESP_OK) {
                    persisted_seized = wanted;
                    ESP_LOGI(TAG, "valvola bloccata %s", wanted ? "salvata in NVS" : "rimossa da NVS");
                } else if (err != ESP_ERR_TIMEOUT) {
                    persisted_seized = wanted;  // niente tentativi a 4 Hz
                    ESP_LOGE(TAG, "salvataggio valvola bloccata fallito: %s", esp_err_to_name(err));
                }
            }
        }

        if (app.leak_persist_pending && app.provisioning) {
            const esp_err_t err = app.provisioning->set_leak_enabled(app.leak_persist_value);
            if (err == ESP_OK) {
                app.leak_persist_pending = false;
                ESP_LOGI(TAG, "leak/enable=%d salvato", app.leak_persist_value ? 1 : 0);
            } else if (err != ESP_ERR_TIMEOUT) {
                app.leak_persist_pending = false;
                ESP_LOGE(TAG, "salvataggio leak/enable fallito: %s (resta attivo fino al riavvio)",
                         esp_err_to_name(err));
            }
        }

        if (app.auto_close_persist_pending && app.provisioning) {
            const esp_err_t err = app.provisioning->set_leak_auto_close(app.auto_close_persist_value);
            if (err == ESP_OK) {
                app.auto_close_persist_pending = false;
                ESP_LOGI(TAG, "leak/auto_close=%d salvato", app.auto_close_persist_value ? 1 : 0);
            } else if (err != ESP_ERR_TIMEOUT) {
                app.auto_close_persist_pending = false;
                ESP_LOGE(TAG, "salvataggio leak/auto_close fallito: %s (resta attivo fino al riavvio)",
                         esp_err_to_name(err));
            }
        }

        // Leggere la generazione prima di TUTTI i dati dello snapshot, OTA
        // compresa: una callback dopo ota->snapshot() non deve etichettare
        // la vecchia versione del manifest con la generazione appena arrivata.
        // Un cambiamento durante il campionamento resta cosi' da pubblicare
        // al giro successivo, anche se stato e percentuale OTA non cambiano.
        const uint32_t seq_at_sample = app.change_seq.load(std::memory_order_acquire);

        // snapshot() prende il mutex di OtaUpdater: una lettura sola per giro.
        // push_write() non tiene piu' quel mutex durante esp_ota_write, ma la
        // cancellazione di settore disabilita comunque la cache per tutti i task
        // non in IRAM, quindi un upload dal browser resta percepibile qui.
        OtaState ota_state = OtaState::Idle;
        int ota_progress = 0;
        OtaSnapshot ota_snapshot{};
        if (ota) {
            ota_snapshot = ota->snapshot();
            ota_state = ota_snapshot.state;
            ota_progress = ota_snapshot.progress;
            app.ota_busy.store(ota_state == OtaState::Downloading || ota_state == OtaState::ReadyToReboot,
                               std::memory_order_relaxed);
            if (ota_state != last_ota_state || ota_progress != last_ota_progress) {
                last_ota_state = ota_state;
                last_ota_progress = ota_progress;
                mark_changed(&app);
            }
        }

        const MeterReading reading = meter ? meter->last() : MeterReading{};
        const int64_t stale_after = (static_cast<int64_t>(boot_settings.meter_poll_ms) * 3 + 5000) * 1000;
        const bool meter_available = reading.valid && now - reading.timestamp_us <= stale_after;
        if (meter_available != last_meter_available) {
            mark_changed(&app);
            last_meter_available = meter_available;
        }

        // --- esercizio periodico della valvola ---
        // Senza orologio "di notte" diventa "nel primo periodo di quiete": il
        // contatore risponde e l'acqua e' ferma da kExerciseQuietUs. Cosi' la
        // chiusura parziale non disturba un prelievo in corso, e un flusso
        // ridotto non viene scambiato per una perdita dal LeakGuard.
        {
            constexpr int64_t kExerciseQuietUs = 60LL * 60 * 1000000;  // 60 minuti
            constexpr int64_t kExerciseRetryUs = 10LL * 60 * 1000000;  // 10 minuti
            const bool still = meter_available &&
                reading.flow_m3h <= boot_settings.leak_flow_threshold;
            if (!still) quiet_since = now;
            // Esito di un esercizio accettato (periodico o da Home Assistant).
            if (valve && app.exercise_watch) {
                const ValveSnapshot v = valve->snapshot();
                const bool moving = v.state == ValveState::Opening || v.state == ValveState::Closing;
                if (v.exercise == ValveExercise::Running) app.exercise_seen_running = true;
                const bool done = !moving && v.exercise != ValveExercise::Running &&
                    (app.exercise_seen_running || now - app.exercise_requested_us > 5000000);
                if (done) {
                    app.exercise_watch = false;
                    const bool completed = app.exercise_seen_running &&
                        (v.exercise == ValveExercise::Ok || v.exercise == ValveExercise::Seized);
                    if (app.exercise_interval_us > 0) {
                        app.next_exercise_us = now + (completed ? app.exercise_interval_us : kExerciseRetryUs);
                    }
                    if (!completed) ESP_LOGW(TAG, "esercizio non concluso (%s): nuovo tentativo fra 10 minuti",
                                             to_string(v.exercise));
                    mark_changed(&app);
                }
            }
            if (valve && app.exercise_interval_us > 0 && now >= app.next_exercise_us &&
                now - quiet_since >= kExerciseQuietUs && !app.exercise_watch &&
                !leak.alarm_latched() &&
                !app.ota_busy.load(std::memory_order_relaxed)) {
                bool reserved;
                {
                    raii::Lock lock(app.command_gate);
                    reserved = app.shutdown_reserved || app.command_active || app.commands->pending();
                }
                const ValveSnapshot v = valve->snapshot();
                // Una valvola gia' segnalata come bloccata non si riesercita da sola:
                // serve un controllo umano (o il pulsante in Home Assistant).
                if (!reserved && v.state == ValveState::Open && v.feedback == ValveFeedback::OpenSide &&
                    !v.feedback_fault && !v.seized) {
                    const esp_err_t err = control.exercise_valve();
                    if (err == ESP_OK) {
                        ESP_LOGI(TAG, "esercizio periodico della valvola avviato");
                        app.exercise_watch = true;
                        app.exercise_seen_running = false;
                        app.exercise_requested_us = now;
                    } else {
                        ESP_LOGW(TAG, "esercizio periodico rinviato: %s", esp_err_to_name(err));
                        app.next_exercise_us = now + kExerciseRetryUs;
                    }
                    mark_changed(&app);
                }
            }
        }

        // Campionamento delle condizioni d'ambiente per il LED. Il contatore non
        // e' considerato perso nei primi kMeterGraceUs dall'avvio: il primo poll
        // Modbus puo' tardare, e un rosso all'accensione sarebbe un falso
        // allarme. Oltre quella soglia il silenzio e' un fatto da mostrare.
        constexpr int64_t kMeterGraceUs = 30000000;
        const WifiState wifi_state = wifi ? wifi->state() : WifiState::Idle;
        app.net_ok.store(wifi_state == WifiState::Connected, std::memory_order_relaxed);
        app.provisioning_ap.store(wifi_state == WifiState::Provisioning, std::memory_order_relaxed);
        app.broker_ok.store(mqtt && mqtt->connected(), std::memory_order_relaxed);
        app.meter_ok.store(meter_available || now < kMeterGraceUs, std::memory_order_relaxed);
        update_led(&app);

        bool verify_due = false;
        if (ota && !image_confirmed && now - last_verify_check >= 1000000) {
            last_verify_check = now;
            image_confirmed = !ota->pending_verify();
            verify_due = !image_confirmed;
        }
        if (verify_due) {
            // Criterio a due livelli. Quello pieno (rete, broker, contatore,
            // valvola) conferma in fretta. Prima era anche l'UNICO: un broker in
            // riavvio, un contatore scollegato o un DHCP lento nei primi 120 s
            // producevano il rollback a ogni installazione, e la conferma manuale
            // via MQTT era inutilizzabile proprio quando serviva. L'upload dal
            // browser "con Home Assistant giu'", documentato come via di riserva,
            // non poteva completarsi mai.
            //
            // Il criterio ridotto chiede cio' che il rollback esiste per
            // proteggere: valvola non in Fault, ciclo di sicurezza vivo (siamo
            // qui) e dispositivo raggiungibile (STA con IP, oppure AP di
            // configurazione) per correggere via portale. Broker e contatore
            // assenti PRIMA dell'aggiornamento non sono colpa del nuovo firmware.
            // Oltre kRollbackAfterUs senza neppure quello, si torna indietro. La
            // conferma manuale resta disponibile da MQTT (ota/set CONFIRM) e dal
            // portale (POST /confirm), che non dipende dal broker.
            constexpr int64_t kConfirmAfterUs = 5000000;        // 5 s con criterio pieno
            constexpr int64_t kDegradedAfterUs = 120000000;     // 2 min con criterio ridotto
            constexpr int64_t kRollbackAfterUs = 600000000;     // 10 min senza alcun criterio
            const bool valve_ok = valve && valve->state() != ValveState::Fault;
            // L'AP conta come "raggiungibile" solo se e' quello di prima
            // configurazione (nessun SSID salvato). Il wifi_manager apre lo stesso
            // AP anche come RIPIEGO dopo cinque connessioni STA fallite o alla
            // perdita dell'IP: se il nuovo firmware ha rotto il Wi-Fi, quel ripiego
            // arriva in pochi secondi e avrebbe confermato proprio la classe di
            // regressione per cui il rollback esiste, su un dispositivo che puo'
            // stare in un locale tecnico dove nessuno raggiunge l'AP.
            const bool reachable = network ||
                (wifi_state == WifiState::Provisioning && boot_settings.wifi_ssid[0] == '\0');
            const bool healthy = network && mqtt && mqtt->connected() && meter_available && valve_ok;
            const bool degraded = reachable && valve_ok;
            const int64_t elapsed = now - verification_start;
            // !rollback_requested: una volta deciso il rollback, un singolo
            // campione buono non deve confermare un'immagine gia' giudicata
            // inadatta. La conferma manuale resta l'override.
            if (rollback_requested) {
                // Il worker OTA esegue il rollback protetto. Se vi rinuncia
                // (ESP_ERR_OTA_ROLLBACK_FAILED: nessuna immagine precedente
                // avviabile) l'immagine resta in pending verify: senza riarmo
                // la verifica restava bloccata per sempre, anche a rete tornata.
                if (!ota->rollback_pending()) {
                    rollback_requested = false;
                    app.rollback_in_progress.store(false, std::memory_order_relaxed);
                    verification_start = now;
                    ESP_LOGE(TAG, "rollback non eseguibile: verifica riarmata, "
                                  "conferma automatica o manuale ancora possibile");
                }
            } else if ((healthy && elapsed >= kConfirmAfterUs) || (degraded && elapsed >= kDegradedAfterUs)) {
                if (!healthy) {
                    ESP_LOGW(TAG, "conferma con criterio ridotto: broker %s, contatore %s",
                             mqtt && mqtt->connected() ? "ok" : "assente",
                             meter_available ? "ok" : "assente");
                }
                const esp_err_t err = ota->confirm_running_image();
                if (err != ESP_OK) ESP_LOGE(TAG, "conferma automatica fallita: %s", esp_err_to_name(err));
            } else if (elapsed >= kRollbackAfterUs) {
                rollback_requested = true;
                app.rollback_in_progress.store(true, std::memory_order_relaxed);
                ESP_LOGE(TAG, "nessun criterio di salute entro %lld s: rollback",
                         static_cast<long long>(kRollbackAfterUs / 1000000));
                ota->rollback_and_reboot();
            }
        }

        // Composizione dello snapshot: sole letture di stato, nessuna chiamata MQTT.
        // Gli accessori prendono brevemente i mutex dei componenti. Nessuna
        // pubblicazione di rete avviene nel ciclo di sicurezza.
        TelemetrySnapshot snapshot;
        snapshot.seq = seq_at_sample;
        // Un solo giro di lock sul LeakGuard: i quattro accessori separati
        // potevano essere attraversati da un update() e restituire uno stato
        // ancora Flowing con il motivo dell'allarme gia' impostato, o viceversa.
        const LeakSnapshot leak_snapshot = leak.snapshot();
        snapshot.leak_state = to_string(leak_snapshot.state);
        snapshot.leak_reason = to_string(leak_snapshot.reason);
        snapshot.leak_volume_m3 = leak_snapshot.episode_volume_m3;
        snapshot.leak_seconds = leak_snapshot.episode_seconds;
        snapshot.leak_enabled = leak_snapshot.enabled;
        snapshot.leak_auto_close = leak_snapshot.auto_close;
        if (valve) {
            const ValveSnapshot valve_status = valve->snapshot();
            snapshot.valve_state = to_string(valve_status.state);
            snapshot.valve_feedback = to_string(valve_status.feedback);
            snapshot.valve_feedback_fault = valve_status.feedback_fault;
            snapshot.valve_exercise = to_string(valve_status.exercise);
            snapshot.valve_seized = valve_status.seized;
        } else {
            snapshot.valve_state = "fault";
        }
        snapshot.meter_available = meter_available;
        if (meter_available) {
            snapshot.meter.total_m3 = reading.total_m3;
            snapshot.meter.flow_m3h = reading.flow_m3h;
            snapshot.meter.temperature_c = reading.temperature_c;
            snapshot.meter.pressure_mpa = reading.pressure_mpa;
            snapshot.meter.reverse_m3 = reading.reverse_m3;
            snapshot.meter.last_month_m3 = reading.last_month_m3;
            snapshot.meter.working_hours = reading.working_hours;
            snapshot.meter.status_code = reading.status_code;
        }
        snapshot.meter_errors = meter ? meter->error_count() : 0;
        snapshot.uptime_s = static_cast<uint32_t>(now / 1000000);
        if (ota) {
            snapshot.has_ota = true;
            std::snprintf(snapshot.ota_latest, sizeof(snapshot.ota_latest), "%s", ota_snapshot.latest_version);
            snapshot.ota_state = to_string(ota_state);
            snapshot.ota_progress = ota_progress;
        }
        telemetry.post(snapshot);

        vTaskDelay(pdMS_TO_TICKS(250));
    }
}
