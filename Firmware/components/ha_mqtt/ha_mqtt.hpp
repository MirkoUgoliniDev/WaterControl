#pragma once

// Client MQTT con auto-discovery Home Assistant.
//
// Il componente non conosce ne' il contatore ne' la valvola: riceve valori
// primitivi e li pubblica. Cosi' resta indipendente dagli altri componenti e il
// cablaggio sta tutto nell'applicazione.
//
// TOPIC (da docs/architecture_watercontrol.md)
//
//   watercontrol/<device_id>/availability      online | offline  (LWT, retained)
//   watercontrol/<device_id>/valve/state       closed|open|opening|closing|unknown|fault
//   watercontrol/<device_id>/valve/set         OPEN | CLOSE          <- comando
//   watercontrol/<device_id>/valve/reset_fault PRESS                 <- recupero esplicito
//   watercontrol/<device_id>/valve/feedback    open_side|not_open_side|both_active|neither_active|settling|unavailable
//   watercontrol/<device_id>/valve/feedback_fault ON | OFF
//   watercontrol/<device_id>/valve/exercise    never|running|ok|seized|aborted (ultimo esercizio)
//   watercontrol/<device_id>/valve/seized      ON | OFF  (valvola che non si muove all'esercizio)
//   watercontrol/<device_id>/valve/exercise/run PRESS                 <- esercizio immediato
//   watercontrol/<device_id>/meter/total       m3   (totalizzatore positivo)
//   watercontrol/<device_id>/meter/flow        m3/h
//   watercontrol/<device_id>/meter/temperature C
//   watercontrol/<device_id>/meter/pressure    bar
//   watercontrol/<device_id>/meter/reverse     m3   (totalizzatore inverso)
//   watercontrol/<device_id>/meter/last_month  m3
//   watercontrol/<device_id>/meter/hours       h    (ore di funzionamento)
//   watercontrol/<device_id>/meter/status      codice allarme del contatore (0 = nessuno)
//   watercontrol/<device_id>/meter/availability online | offline (contatore che risponde)
//   watercontrol/<device_id>/leak/state        idle|flowing|alarm|disabled
//   watercontrol/<device_id>/leak/alarm        ON | OFF  (allarme agganciato)
//   watercontrol/<device_id>/leak/reason       none|continuous_flow|volume_limit|meter_silent
//   watercontrol/<device_id>/leak/volume       m3   (erogazione in corso)
//   watercontrol/<device_id>/leak/duration     s    (erogazione in corso)
//   watercontrol/<device_id>/leak/ack          PRESS                 <- comando
//   watercontrol/<device_id>/leak/enable       ON | OFF              <- comando
//   watercontrol/<device_id>/leak/enabled      ON | OFF  (stato della protezione)
//   watercontrol/<device_id>/leak/auto_close/set ON | OFF            <- comando
//   watercontrol/<device_id>/leak/auto_close   ON | OFF  (chiusura automatica)
//   watercontrol/<device_id>/diag/uptime       s
//   watercontrol/<device_id>/diag/heap         byte liberi (interna + PSRAM)
//   watercontrol/<device_id>/diag/largest_block byte del piu' grande blocco interno contiguo
//   watercontrol/<device_id>/diag/min_free      minimo storico di RAM interna libera
//   watercontrol/<device_id>/diag/meter_errors conteggio letture fallite
//   watercontrol/<device_id>/diag/mqtt_dropped  accodamenti MQTT falliti (outbox piena)
//   watercontrol/<device_id>/ota/state         JSON per la entity update di HA
//   watercontrol/<device_id>/ota/set           INSTALL | CHECK | CONFIRM | <url del .bin>
//   watercontrol/<device_id>/ota/status        idle|checking|downloading|...
//   homeassistant/status                       online | offline       <- birth di HA
//
// Il discovery viene pubblicato su homeassistant/<component>/<device_id>/<id>/config
// a ogni connessione e a ogni "online" di Home Assistant, retained: HA ricrea le
// entita' da solo dopo un riavvio del broker. La valvola e' un'entita' MQTT
// "valve" (open/opening/closed/closing); la vecchia config "switch" viene
// cancellata con un payload vuoto retained.

#include <cstdint>
#include <memory>

#include "esp_err.h"
#include "mqtt_client.h"

#include "wc_raii.hpp"

namespace watercontrol {

enum class HaCommand : uint8_t {
    ValveOpen,
    ValveClose,
    ValveResetFault,
    ValveExercise,     // ciclo di esercizio anti-grippaggio immediato
    LeakAcknowledge,
    LeakEnable,
    LeakDisable,
    LeakAutoCloseOn,   // close the valve on future leak alarms
    LeakAutoCloseOff,  // leak alarms only notify
    OtaInstall,   // installa la versione annunciata dal manifest
    OtaCheck,     // rilegge il manifest
    OtaFromUrl,   // scarica dall'URL in HaCommandArgs::url
    OtaConfirm,   // conferma manualmente l'immagine, annullando il rollback
};

// Argomenti opzionali del comando. url e' valorizzato solo per OtaFromUrl.
struct HaCommandArgs {
    char url[160] = "";
};

const char* to_string(HaCommand command);

struct HaMqttConfig {
    char uri[96] = "mqtt://homeassistant.local:1883";
    char username[64] = "";
    char password[64] = "";
    char device_id[32] = "watercontrol";
    char device_name[48] = "WaterControl";
};

// Valori del contatore da pubblicare. Struttura propria di ha_mqtt: il
// componente resta indipendente da meter_panda.
struct MeterValues {
    float total_m3 = 0.0f;
    float flow_m3h = 0.0f;
    float temperature_c = 0.0f;
    float pressure_mpa = 0.0f;
    float reverse_m3 = 0.0f;
    float last_month_m3 = 0.0f;
    float working_hours = 0.0f;
    uint32_t status_code = 0;  // codice di allarme del contatore, 0 = nessuno
};

// Invocata nel task MQTT: non bloccare, accodare e uscire.
using HaCommandCallback = void (*)(HaCommand command, const HaCommandArgs& args, void* ctx);

class HaMqtt {
public:
    static std::unique_ptr<HaMqtt> create(const HaMqttConfig& config);
    ~HaMqtt();

    HaMqtt(const HaMqtt&) = delete;
    HaMqtt& operator=(const HaMqtt&) = delete;

    bool connected() const;
    static bool valid_device_id(const char* id);
    bool needs_snapshot() const;
    bool take_snapshot_request();
    bool publish_meter_available(bool online);
    bool publish_leak_enabled(bool enabled);
    bool publish_leak_auto_close(bool auto_close);
    void set_command_callback(HaCommandCallback cb, void* ctx);

    // I publish sono no-op finche' il client non e' connesso: chiamarli sempre
    // e' sicuro, non serve controllare connected() prima.
    bool publish_meter(const MeterValues& values);
    bool publish_valve_state(const char* state);
    bool publish_valve_feedback(const char* feedback, bool fault);
    bool publish_valve_exercise(const char* result, bool seized);
    bool publish_leak(const char* state, const char* reason, float episode_volume_m3 = 0.0f,
                      uint32_t episode_seconds = 0);
    // largest_block e min_free_internal distinguono la frammentazione dal semplice
    // consumo: heap piatto con largest_block che scende significa frammentazione.
    bool publish_diagnostics(uint32_t meter_errors, uint32_t uptime_s, uint32_t free_heap,
                             uint32_t largest_block, uint32_t min_free_internal);
    // installed/latest alimentano la entity "update" di Home Assistant; state e
    // progress alimentano il sensore diagnostico e la barra di avanzamento.
    bool publish_ota(const char* installed_version, const char* latest_version,
                     const char* state, int progress);
    bool publish_availability(bool online);

private:
    HaMqtt() = default;
    esp_err_t init(const HaMqttConfig& config);

    static void event_handler(void* args, esp_event_base_t base, int32_t id, void* data);
    void on_connected();
    void on_data(const esp_mqtt_event_t& event);

    bool publish(const char* suffix, const char* payload, int qos = 1, bool retain = true);
    bool publish_float(const char* suffix, float value, int decimals, int qos = 1, bool retain = true);
    bool publish_discovery();
    bool publish_sensor_discovery(const char* object_id, const char* name, const char* state_suffix,
                                  const char* unit, const char* device_class,
                                  const char* state_class, const char* icon, bool diagnostic);
    bool publish_entity(const char* component, const char* id, const char* name,
                        const char* state_suffix, const char* command_suffix,
                        const char* extra, bool meter = false);
    bool enqueue(const char* topic, const char* payload, int qos = 1, bool retain = true);
    void topic(char* out, size_t out_len, const char* suffix) const;

    HaMqttConfig cfg_{};
    esp_mqtt_client_handle_t client_ = nullptr;

    mutable raii::Mutex mutex_{};
    raii::BinarySemaphore shutdown_closed_{};
    // Borrowed from MQTT, accessed only on its task; refreshed before reconnect.
    esp_transport_handle_t transport_ = nullptr;
    bool started_ = false;
    bool shutting_down_ = false;
    bool connected_ = false;
    bool snapshot_requested_ = false;
    bool discovery_pending_ = false;
    uint32_t connection_generation_ = 0;

    // Backoff sul retry della discovery. Senza, un solo accodamento fallito su 23
    // faceva ripetere l'intera discovery dopo 1 s: siccome la causa del fallimento
    // e' l'outbox piena, il retry la teneva piena (~46 enqueue/s a tempo indefinito).
    int64_t discovery_retry_at_us_ = 0;
    uint32_t discovery_backoff_ms_ = 1000;

    // Accodamenti rifiutati, quasi sempre per outbox piena. Pubblicato su
    // diag/mqtt_dropped: se cresce, il dispositivo sta producendo piu' messaggi di
    // quanti la rete o il broker ne assorbano.
    uint32_t dropped_ = 0;

    HaCommandCallback callback_ = nullptr;
    void* callback_ctx_ = nullptr;
};

}  // namespace watercontrol
