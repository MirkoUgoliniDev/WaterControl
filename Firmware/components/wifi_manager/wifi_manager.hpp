#pragma once

// Gestione Wi-Fi con fallback ad access point.
//
// Se sono presenti credenziali si tenta la connessione come STA; dopo
// max_retries tentativi falliti si affianca un AP (modalita' APSTA), cosi' il
// dispositivo resta raggiungibile per la riconfigurazione anche se la rete di
// casa cambia nome o password. Senza credenziali si parte direttamente in AP.
//
// L'AP non e' uno stato terminale: la STA resta viva e viene ritentata ogni
// sta_retry_interval_ms. Un riavvio del router che duri piu' di max_retries
// riassociazioni non deve lasciare un controllore dell'acqua irraggiungibile
// fino a un intervento manuale. Quando la STA riprende l'IP, l'AP viene chiuso.
//
// L'oggetto possiede: handler di eventi registrati, netif, driver Wi-Fi e event
// group. Il distruttore li rilascia in ordine inverso.
//
// esp_netif_init() e esp_event_loop_create_default() sono inizializzazioni
// globali di processo e NON vengono disfatte nel distruttore: ESP-IDF non
// supporta bene il loro teardown e altri componenti potrebbero dipenderne.

#include <cstdint>
#include <memory>
#include <atomic>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "wc_raii.hpp"

namespace watercontrol {

enum class WifiState : uint8_t {
    Idle,
    Connecting,   // STA in tentativo di connessione
    Connected,    // STA associata e con IP
    Provisioning, // AP attivo, in attesa di configurazione
    Failed,
};

const char* to_string(WifiState state);

struct WifiManagerConfig {
    char ssid[33] = "";
    char password[65] = "";

    char ap_ssid[33] = "WaterControl-Setup";
    char ap_password[65] = "watercontrol";  // WPA2 richiede almeno 8 caratteri
    uint8_t ap_channel = 1;
    uint8_t ap_max_connections = 2;

    char hostname[32] = "watercontrol";
    uint8_t max_retries = 5;

    // Ogni quanto ritentare la STA scollegata, anche se l'AP non parte. Dopo il
    // ripiego su AP ogni scatto fa UN solo tentativo: con 10 minuti un riavvio
    // del router di due minuti lasciava Home Assistant senza controllo fino a
    // 10 minuti; un tentativo al minuto occupa la radio per ~5% del tempo.
    uint32_t sta_retry_interval_ms = 60000;
};

using WifiStateCallback = void (*)(WifiState state, void* ctx);

class WifiManager {
public:
    // Create/destroy outside every default-event-loop callback. Teardown
    // (including a failed create) dispatches netif release to that loop and
    // waits for completion so the SDK's shared default handlers are joined.
    static std::unique_ptr<WifiManager> create(const WifiManagerConfig& config);
    ~WifiManager();

    WifiManager(const WifiManager&) = delete;
    WifiManager& operator=(const WifiManager&) = delete;

    WifiState state() const;
    bool provisioning() const { return state() == WifiState::Provisioning; }

    // Attende l'ottenimento di un IP. timeout_ms == 0 -> attesa infinita.
    // Ritorna false anche quando si finisce in modalita' AP.
    bool wait_connected(uint32_t timeout_ms) const;

    // Indirizzo IP corrente in forma testuale ("0.0.0.0" se non assegnato).
    void ip_address(char* out, size_t out_len) const;

    // Callback registration is synchronized, but replacement does not join an
    // already copied callback. Keep ctx alive until this owner is destroyed.
    // Do not create/destroy WifiManager from any default-event-loop callback.
    void set_state_callback(WifiStateCallback cb, void* ctx);

private:
    WifiManager() = default;

    esp_err_t init(const WifiManagerConfig& config);
    esp_err_t start_sta();
    esp_err_t start_ap();
    void stop_ap();
    static void retry_timer_cb(void* arg);
    void retry_sta();
    void connect_sta();
    bool record_sta_failure();
    void release_netifs();

    static void event_handler(void* args, esp_event_base_t base, int32_t id, void* data);
    void handle_wifi_event(int32_t id, void* data);
    void handle_ip_event(int32_t id, void* data);
    void set_state(WifiState state);

    WifiManagerConfig cfg_{};

    // Netif/handlers are initialized before driver startup, then owned by the
    // default event loop until destructor unregisters and joins its handlers.
    // Timer callback only posts an event; all driver calls run on that loop.
    // started_ is also assigned immediately after esp_wifi_start by the factory
    // task, so it must be atomic even when WIFI_EVENT callbacks race startup.
    esp_netif_t* netif_sta_ = nullptr;
    esp_netif_t* netif_ap_ = nullptr;
    esp_event_handler_instance_t wifi_handler_ = nullptr;
    esp_event_handler_instance_t ip_handler_ = nullptr;
    esp_event_handler_instance_t retry_handler_ = nullptr;
    EventGroupHandle_t events_ = nullptr;
    esp_timer_handle_t retry_timer_ = nullptr;

    bool wifi_initialised_ = false;
    bool owns_wifi_slot_ = false;
    std::atomic<bool> started_{false};
    std::atomic<bool> shutting_down_{false};
    raii::BinarySemaphore netifs_released_{};

    // Protegge lo stato condiviso fra il task degli eventi e i lettori applicativi
    // (state(), ip_address()). Prima erano campi nudi con un volatile, che non
    // da' ne' atomicita' ne' ordinamento: era l'unico componente del progetto
    // senza mutex.
    mutable raii::Mutex mutex_{};
    WifiState state_ = WifiState::Idle;
    uint8_t retries_ = 0;
    uint32_t ip_addr_ = 0;
    bool ap_active_ = false;
    bool fallback_needed_ = false; // owned by the default event loop

    WifiStateCallback callback_ = nullptr;
    void* callback_ctx_ = nullptr;
};

}  // namespace watercontrol
