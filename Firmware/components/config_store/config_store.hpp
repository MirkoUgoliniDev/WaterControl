#pragma once

// Persistenza della configurazione su NVS con ownership esplicito.
//
// ConfigStore possiede l'handle NVS: si apre in open() e si chiude nel
// distruttore. Nessun handle globale, nessuna chiamata a nvs_close() sparsa nel
// codice applicativo.
//
// WaterControlSettings e' il set di parametri del dispositivo: si carica da NVS
// con load(), si salva con save(). I campi mancanti restano ai default, cosi'
// un dispositivo mai configurato parte comunque.

#include <cstdint>
#include <memory>

#include "esp_err.h"
#include "nvs.h"

namespace watercontrol {

class ConfigStore {
public:
    // Apre (creandolo se serve) il namespace NVS indicato. Ritorna nullptr e
    // logga se nvs_flash non e' inizializzato o il namespace non e' apribile.
    static std::unique_ptr<ConfigStore> open(const char* nvs_namespace = "watercontrol");

    // Inizializza il partizionamento NVS. Va chiamata una volta all'avvio,
    // prima di open(). Gestisce da sola il caso "partizione da riformattare".
    static esp_err_t init_flash();

    ~ConfigStore();

    ConfigStore(const ConfigStore&) = delete;
    ConfigStore& operator=(const ConfigStore&) = delete;
    ConfigStore(ConfigStore&&) = delete;
    ConfigStore& operator=(ConfigStore&&) = delete;

    // I getter non falliscono: se la chiave manca restituiscono il default.
    void get_str(const char* key, char* out, size_t out_len, const char* fallback) const;
    uint32_t get_u32(const char* key, uint32_t fallback) const;
    int32_t get_i32(const char* key, int32_t fallback) const;
    bool get_bool(const char* key, bool fallback) const;
    float get_float(const char* key, float fallback) const;

    esp_err_t set_str(const char* key, const char* value);
    esp_err_t set_u32(const char* key, uint32_t value);
    esp_err_t set_i32(const char* key, int32_t value);
    esp_err_t set_bool(const char* key, bool value);
    esp_err_t set_float(const char* key, float value);

    esp_err_t erase(const char* key);
    esp_err_t erase_all();
    esp_err_t commit();

private:
    ConfigStore() = default;
    esp_err_t init(const char* nvs_namespace);

    nvs_handle_t handle_ = 0;
    bool opened_ = false;
};

// Allarme perdita agganciato (valore di LeakReason, 0 = nessuno). Fuori da
// WaterControlSettings: non e' configurazione, e' stato di sicurezza che deve
// sopravvivere a un reset fino all'acknowledge, e non va toccato da /save.
inline constexpr const char* kLeakLatchKey = "lk_latch";
// Scrive (reason != 0) o cancella la chiave e fa commit.
esp_err_t persist_leak_latch(ConfigStore& store, uint8_t reason);

// Valvola trovata bloccata dall'esercizio anti-grippaggio. Stesso principio di
// kLeakLatchKey: e' stato di sicurezza, non configurazione, e un riavvio (OTA,
// /save, black-out) non deve farlo sparire facendo sembrare sana una valvola
// che forse non chiude. Cancellata quando una manovra prova il movimento.
inline constexpr const char* kValveSeizedKey = "vlv_seized";
// Scrive (seized) o cancella la chiave e fa commit.
esp_err_t persist_valve_seized(ConfigStore& store, bool seized);

// Parametri applicativi del dispositivo.
struct WaterControlSettings {
    static constexpr size_t kStrLen = 64;

    char wifi_ssid[kStrLen] = "";
    char wifi_password[kStrLen] = "";
    char mqtt_uri[kStrLen] = "mqtt://homeassistant.local:1883";
    char mqtt_user[kStrLen] = "";
    char mqtt_password[kStrLen] = "";
    // Identita' tecnica runtime: derivata sempre dal MAC completo, mai da NVS
    // o dal nome modificabile. Vuota finche' initialize_identity() non riesce.
    char device_id[kStrLen] = "";
    char device_name[48] = "WaterControl";

    // Password del portale di configurazione (utente "admin"). Se vuota, load()
    // ne genera una dal MAC e la scrive nel log di avvio: il server HTTP resta
    // attivo anche a dispositivo online, e /save e /update sono in grado di
    // riconfigurare la rete e di riscrivere il firmware.
    char admin_password[kStrLen] = "";

    // Contatore Panda PWM-S su Modbus RTU
    uint8_t meter_slave_addr = 1;
    uint32_t meter_baud = 2400;      // default di fabbrica: 2400 8E1
    uint32_t meter_poll_ms = 10000;

    // Protezione perdite
    bool leak_guard_enabled = true;
    float leak_flow_threshold = 0.05f;   // m3/h oltre cui il flusso e' "attivo"
    uint32_t leak_continuous_min = 60;   // minuti di flusso continuo -> allarme
    float leak_volume_limit = 0.5f;      // m3 in una singola erogazione -> allarme
    bool leak_auto_close = false;        // chiusura automatica della valvola

    bool valve_open_on_boot = false;     // se true apre la valvola all'avvio
    // Esercizio anti-grippaggio: ogni quanti giorni chiudere parzialmente e
    // riaprire la valvola (0 = disattivato, massimo 90).
    uint32_t valve_exercise_days = 14;

    // Aggiornamento firmware: URL del manifest JSON
    // {"version":"1.1.0","url":"http://host/watercontrol.bin"}
    char ota_manifest_url[128] = "";

    // false se load() ha trovato la chiave di validita' assente o non
    // confermata, cioe' se un salvataggio precedente e' stato interrotto a meta'
    // (riavvio o black-out fra la prima e l'ultima delle sedici scritture NVS).
    // Non e' persistito: lo imposta load(). Se false, load() scarta i campi
    // non confermati e usa i default con AP di recupero e nessuna apertura
    // automatica; conserva solo la password del portale.
    bool complete = true;

    esp_err_t load(const ConfigStore& store);
    esp_err_t save(ConfigStore& store) const;

    // Usabile anche senza NVS. Un errore lascia l'ID vuoto e viene propagato.
    esp_err_t initialize_identity();
    // Nome UTF-8 di 1..47 byte, senza controlli e non composto solo da spazi.
    static bool valid_device_name(const char* name);

    // Riporta i campi numerici nel dominio valido. Chiamata da load() e da
    // save(): i valori arrivano da un form HTTP senza vincoli e da chiavi NVS
    // che possono essere state scritte da una versione precedente del firmware.
    void sanitize();
    bool wifi_configured() const { return wifi_ssid[0] != '\0'; }
    void log() const;
};

}  // namespace watercontrol
