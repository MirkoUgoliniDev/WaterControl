#include "wifi_manager.hpp"

#include <cstdio>
#include <cstring>
#include <new>

#include "esp_log.h"
#include "esp_wifi_default.h"

namespace watercontrol {

namespace {

const char* TAG = "wifi_manager";

constexpr EventBits_t kBitConnected = BIT0;
constexpr EventBits_t kBitFailed = BIT1;
constexpr int32_t kRetryEvent = 0;
constexpr int32_t kReleaseNetifsEvent = 1;
ESP_EVENT_DEFINE_BASE(WATERCONTROL_WIFI_RETRY);
std::atomic_flag wifi_owner = ATOMIC_FLAG_INIT;

esp_netif_t* create_netif(bool ap)
{
    // esp_netif_create_default_wifi_* asserts/ESP_ERROR_CHECKs on allocation
    // failures. Use its public steps explicitly so a failed factory unwinds.
    const esp_netif_config_t ap_config = ESP_NETIF_DEFAULT_WIFI_AP();
    const esp_netif_config_t sta_config = ESP_NETIF_DEFAULT_WIFI_STA();
    const esp_netif_config_t& config = ap ? ap_config : sta_config;
    esp_netif_t* netif = esp_netif_new(&config);
    if (!netif) return nullptr;
    esp_err_t err = ap ? esp_netif_attach_wifi_ap(netif) : esp_netif_attach_wifi_station(netif);
    if (err == ESP_OK)
        err = ap ? esp_wifi_set_default_wifi_ap_handlers() : esp_wifi_set_default_wifi_sta_handlers();
    if (err != ESP_OK) {
        esp_netif_destroy_default_wifi(netif);
        return nullptr;
    }
    return netif;
}

}  // namespace

const char* to_string(WifiState state)
{
    switch (state) {
        case WifiState::Idle:         return "idle";
        case WifiState::Connecting:   return "connecting";
        case WifiState::Connected:    return "connected";
        case WifiState::Provisioning: return "provisioning";
        case WifiState::Failed:       return "failed";
    }
    return "invalid";
}

std::unique_ptr<WifiManager> WifiManager::create(const WifiManagerConfig& config)
{
    if (std::memchr(config.ssid, 0, sizeof(config.ssid)) == nullptr ||
        std::memchr(config.password, 0, sizeof(config.password)) == nullptr ||
        std::memchr(config.ap_ssid, 0, sizeof(config.ap_ssid)) == nullptr ||
        std::memchr(config.ap_password, 0, sizeof(config.ap_password)) == nullptr ||
        std::memchr(config.hostname, 0, sizeof(config.hostname)) == nullptr ||
        config.ap_ssid[0] == '\0' || config.sta_retry_interval_ms == 0) {
        ESP_LOGE(TAG, "configurazione Wi-Fi non valida");
        return nullptr;
    }
    if (std::strlen(config.ap_password) > 0 && std::strlen(config.ap_password) < 8) {
        ESP_LOGE(TAG, "password AP troppo corta: WPA2 richiede almeno 8 caratteri");
        return nullptr;
    }

    std::unique_ptr<WifiManager> wifi(new (std::nothrow) WifiManager());
    if (!wifi) return nullptr;
    // The Wi-Fi driver/default netifs are global resources. A second factory
    // must not fail halfway then tear down the first manager's driver.
    if (wifi_owner.test_and_set(std::memory_order_acquire)) return nullptr;
    wifi->owns_wifi_slot_ = true;
    if (wifi->init(config) != ESP_OK) {
        return nullptr;
    }
    return wifi;
}

esp_err_t WifiManager::init(const WifiManagerConfig& config)
{
    if (!mutex_.valid() || !netifs_released_.valid()) return ESP_ERR_NO_MEM;
    cfg_ = config;

    events_ = xEventGroupCreate();
    if (events_ == nullptr) {
        return ESP_ERR_NO_MEM;
    }

    // Inizializzazioni globali: idempotenti, non disfatte nel distruttore.
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) {
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init fallita: %s", esp_err_to_name(err));
        return err;
    }
    wifi_initialised_ = true;

    err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                              &WifiManager::event_handler, this, &wifi_handler_);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID,
                                              &WifiManager::event_handler, this, &ip_handler_);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_event_handler_instance_register(WATERCONTROL_WIFI_RETRY, ESP_EVENT_ANY_ID,
                                              &WifiManager::event_handler, this, &retry_handler_);
    if (err != ESP_OK) return err;

    const esp_timer_create_args_t timer_args = {
        .callback = &WifiManager::retry_timer_cb,
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "wifi_retry",
        .skip_unhandled_events = true,
    };
    err = esp_timer_create(&timer_args, &retry_timer_);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_timer_create fallita: %s", esp_err_to_name(err));
        return err;
    }

    const bool have_credentials = cfg_.ssid[0] != '\0';
    if (!have_credentials) {
        ESP_LOGW(TAG, "nessuna credenziale salvata, avvio in modalita' provisioning");
        return start_ap();
    }
    err = start_sta();
    if (err != ESP_OK) return err;
    // Establish recovery before returning a usable manager. Keep this timer
    // armed for the entire STA lifetime: connected ticks do nothing, and no
    // failure to start an AP can strand the station without a recovery source.
    err = esp_timer_start_periodic(
        retry_timer_, static_cast<uint64_t>(cfg_.sta_retry_interval_ms) * 1000ULL);
    if (err != ESP_OK) ESP_LOGE(TAG, "avvio timer recupero fallito: %s", esp_err_to_name(err));
    return err;
}

esp_err_t WifiManager::start_sta()
{
    netif_sta_ = create_netif(false);
    if (netif_sta_ == nullptr) {
        return ESP_FAIL;
    }
    esp_netif_set_hostname(netif_sta_, cfg_.hostname);

    wifi_config_t wifi_cfg{};
    // I campi ESP-IDF possono occupare tutti i byte, senza terminatore finale.
    std::memcpy(wifi_cfg.sta.ssid, cfg_.ssid, sizeof(wifi_cfg.sta.ssid));
    std::memcpy(wifi_cfg.sta.password, cfg_.password, sizeof(wifi_cfg.sta.password));

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
    if (err != ESP_OK) {
        return err;
    }

    { raii::Lock lock(mutex_); retries_ = 0; }
    set_state(WifiState::Connecting);

    err = esp_wifi_start();
    if (err != ESP_OK) {
        return err;
    }
    started_ = true;

    ESP_LOGI(TAG, "connessione a '%s'", cfg_.ssid);
    return ESP_OK;
}

esp_err_t WifiManager::start_ap()
{
    bool active;
    { raii::Lock lock(mutex_); active = ap_active_; }
    if (active) {
        set_state(WifiState::Provisioning);
        return ESP_OK;
    }
    // Idempotente: senza questo controllo una seconda chiamata sovrascriverebbe
    // netif_ap_ perdendo l'interfaccia precedente (~500 B piu' la netif lwIP).
    if (netif_ap_ == nullptr) {
        netif_ap_ = create_netif(true);
        if (netif_ap_ == nullptr) {
            return ESP_FAIL;
        }
    }

    wifi_config_t wifi_cfg{};
    std::memcpy(wifi_cfg.ap.ssid, cfg_.ap_ssid, sizeof(wifi_cfg.ap.ssid));
    wifi_cfg.ap.ssid_len = static_cast<uint8_t>(std::strlen(cfg_.ap_ssid));
    wifi_cfg.ap.channel = cfg_.ap_channel;
    wifi_cfg.ap.max_connection = cfg_.ap_max_connections;

    if (cfg_.ap_password[0] == '\0') {
        wifi_cfg.ap.authmode = WIFI_AUTH_OPEN;
    } else {
        std::memcpy(wifi_cfg.ap.password, cfg_.ap_password, sizeof(wifi_cfg.ap.password));
        wifi_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    }

    // Se la STA e' viva l'AP le si affianca invece di sostituirla: e' cio' che
    // permette di riprendere la rete di casa quando torna.
    esp_err_t err = esp_wifi_set_mode(netif_sta_ != nullptr ? WIFI_MODE_APSTA : WIFI_MODE_AP);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_wifi_set_config(WIFI_IF_AP, &wifi_cfg);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_wifi_start();
    if (err != ESP_OK) {
        return err;
    }
    started_ = true;

    { raii::Lock lock(mutex_); ap_active_ = true; }
    set_state(WifiState::Provisioning);
    xEventGroupSetBits(events_, kBitFailed);  // sblocca chi attende wait_connected()

    ESP_LOGI(TAG, "AP '%s' attivo, %s -- collegarsi a 192.168.4.1", cfg_.ap_ssid,
             cfg_.ap_password[0] == '\0' ? "aperto" : "protetto WPA2");
    return ESP_OK;
}

void WifiManager::stop_ap()
{
    {
        raii::Lock lock(mutex_);
        // A failed AP setup can still have allocated its netif and changed
        // the driver to APSTA; clean that partial fallback up on STA recovery.
        if (!ap_active_ && netif_ap_ == nullptr) return;
    }
    if (netif_sta_ != nullptr && esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) {
        ESP_LOGW(TAG, "impossibile chiudere l'AP: mantengo l'interfaccia attiva");
        return;
    }
    { raii::Lock lock(mutex_); ap_active_ = false; }
    if (netif_ap_ != nullptr) {
        esp_netif_destroy_default_wifi(netif_ap_);
        netif_ap_ = nullptr;
    }
    ESP_LOGI(TAG, "AP di configurazione chiuso: la rete principale e' tornata");
}

void WifiManager::retry_timer_cb(void* /*arg*/)
{
    // Never wait for the Wi-Fi driver on esp_timer: every TASK timer shares it.
    // A full event queue merely skips this attempt; the periodic timer retries.
    esp_event_post(WATERCONTROL_WIFI_RETRY, kRetryEvent, nullptr, 0, 0);
}

// Serialized with Wi-Fi/IP callbacks by the default event loop.
void WifiManager::retry_sta()
{
    if (shutting_down_) return;
    // Il lock si rilascia PRIMA di chiamare il driver. esp_wifi_connect() non e'
    // un semplice post: prende il lock delle API Wi-Fi e attende che il task
    // wifi processi il messaggio, quindi puo' impiegare parecchio se quel task e'
    // occupato (scan in corso, canale congestionato). Tenendo mutex_ per tutta
    // quella durata, il task main si bloccherebbe sulla state() che chiama a ogni
    // giro del ciclo di sicurezza, e con lui leak.tick(), la coda comandi e la
    // telemetria; il task sys_evt, fermo sullo stesso mutex, smetterebbe di
    // svuotare la coda del default event loop, che e' condivisa con tutto il
    // sistema. Resta una finestra fra il controllo e la connect in cui
    // l'associazione puo' completarsi: il prezzo e' una riassociazione superflua,
    // incomparabilmente meno grave.
    {
        raii::Lock lock(mutex_);
        if (state_ == WifiState::Connected) return;
        // Before fallback, preserve failures across timer ticks: slow failures
        // must still exhaust max_retries and make provisioning available.
        // After fallback, one attempt per tick: a burst of max_retries scans
        // every interval would keep disturbing clients of the setup AP.
        if (fallback_needed_) retries_ = cfg_.max_retries;
    }
    if (fallback_needed_ && start_ap() != ESP_OK) {
        ESP_LOGW(TAG, "AP non disponibile: ritento al prossimo intervallo");
        set_state(WifiState::Failed);
    }
    ESP_LOGI(TAG, "nuovo tentativo di connessione a '%s'", cfg_.ssid);
    connect_sta();
}

// One call per event/timer tick, never a recursive retry. A rejected request
// does not promise a DISCONNECTED event, so account for it here. WIFI_STATE
// means an operation is already in progress and is not a failed attempt.
void WifiManager::connect_sta()
{
    if (shutting_down_) return;
    const esp_err_t err = esp_wifi_connect();
    if (err == ESP_OK || err == ESP_ERR_WIFI_STATE) return;
    ESP_LOGW(TAG, "tentativo STA rifiutato: %s", esp_err_to_name(err));
    record_sta_failure();
}

// Count failed attempts, not submissions: an accepted connect is counted only
// when DISCONNECTED arrives. max_retries excludes the initial attempt.
bool WifiManager::record_sta_failure()
{
    {
        raii::Lock lock(mutex_);
        if (retries_ < cfg_.max_retries) {
            ++retries_;
            return true;
        }
    }
    xEventGroupSetBits(events_, kBitFailed);
    if (!fallback_needed_) {
        fallback_needed_ = true;
        const esp_err_t err = start_ap();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "avvio AP fallito: %s; recupero STA resta attivo",
                     esp_err_to_name(err));
            set_state(WifiState::Failed);
        }
    } else {
        bool active;
        { raii::Lock lock(mutex_); active = ap_active_; }
        set_state(active ? WifiState::Provisioning : WifiState::Failed);
    }
    return false;
}

WifiManager::~WifiManager()
{
    shutting_down_ = true;
    // Stop and join timer dispatch before removing its event consumer. A plain
    // stop/delete plus mutex fence cannot join work done outside that mutex.
    if (retry_timer_ != nullptr) {
        ESP_ERROR_CHECK(esp_timer_stop_blocking(retry_timer_, portMAX_DELAY));
    }
    // ORDINE OBBLIGATORIO. Prima si deregistrano gli handler: finche' sono
    // registrati il task sys_evt puo' entrare in handle_wifi_event() e usare
    // events_ e netif_ap_ --
    // cioe' proprio le risorse che stiamo per liberare. Cancellare il timer per
    // primo lasciava una finestra in cui sys_evt armava un handle gia' free().
    if (ip_handler_ != nullptr) {
        esp_event_handler_instance_unregister(IP_EVENT, ESP_EVENT_ANY_ID, ip_handler_);
        ip_handler_ = nullptr;
    }
    if (wifi_handler_ != nullptr) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_handler_);
        wifi_handler_ = nullptr;
    }
    if (retry_timer_ != nullptr) {
        // The timer remains stopped while its queued event consumer is joined.
        ESP_ERROR_CHECK(esp_timer_stop_blocking(retry_timer_, portMAX_DELAY));
        ESP_ERROR_CHECK(esp_timer_delete(retry_timer_));
        retry_timer_ = nullptr;
    }

    if (started_) {
        esp_wifi_stop();
        started_ = false;
    }
    if (wifi_initialised_) {
        esp_wifi_deinit();
        wifi_initialised_ = false;
    }
    if (netif_sta_ != nullptr || netif_ap_ != nullptr) {
        // The SDK's default handlers are shared by STA/AP. Destroying the
        // first netif does NOT unregister/join them while the other survives.
        // Release on their event loop so no default callback can retain a
        // driver/netif pointer while we free it (notably queued STA_STOP).
        ESP_ERROR_CHECK(esp_event_post(WATERCONTROL_WIFI_RETRY, kReleaseNetifsEvent,
                                        nullptr, 0, portMAX_DELAY));
        netifs_released_.take(portMAX_DELAY);
    }
    if (retry_handler_ != nullptr) {
        // Join the completion callback itself before releasing this object.
        esp_event_handler_instance_unregister(WATERCONTROL_WIFI_RETRY, ESP_EVENT_ANY_ID,
                                                retry_handler_);
        retry_handler_ = nullptr;
    }
    if (events_ != nullptr) {
        vEventGroupDelete(events_);
        events_ = nullptr;
    }
    if (owns_wifi_slot_) wifi_owner.clear(std::memory_order_release);
    ESP_LOGI(TAG, "Wi-Fi rilasciato");
}

void WifiManager::release_netifs()
{
    if (netif_sta_ != nullptr) {
        esp_netif_destroy_default_wifi(netif_sta_);
        netif_sta_ = nullptr;
    }
    if (netif_ap_ != nullptr) {
        esp_netif_destroy_default_wifi(netif_ap_);
        netif_ap_ = nullptr;
    }
    netifs_released_.give();
}

void WifiManager::event_handler(void* args, esp_event_base_t base, int32_t id, void* data)
{
    auto* self = static_cast<WifiManager*>(args);
    if (base == WIFI_EVENT) {
        self->handle_wifi_event(id, data);
    } else if (base == IP_EVENT) {
        self->handle_ip_event(id, data);
    } else if (base == WATERCONTROL_WIFI_RETRY) {
        if (id == kReleaseNetifsEvent) self->release_netifs();
        else if (id == kRetryEvent) self->retry_sta();
    }
}

void WifiManager::handle_wifi_event(int32_t id, void* data)
{
    switch (id) {
        case WIFI_EVENT_STA_START:
            connect_sta();
            break;

        case WIFI_EVENT_STA_DISCONNECTED: {
            // Il codice motivo distingue password errata (15/204), SSID non
            // trovato (201) e rifiuto dell'AP: senza, il log mostrava solo l'AP.
            if (const auto* ev = static_cast<const wifi_event_sta_disconnected_t*>(data)) {
                ESP_LOGW(TAG, "connessione a '%s' fallita: motivo %u, RSSI %d dBm", cfg_.ssid,
                         static_cast<unsigned>(ev->reason), static_cast<int>(ev->rssi));
            }
            xEventGroupClearBits(events_, kBitConnected);
            {
                raii::Lock lock(mutex_);
                ip_addr_ = 0;
            }
            if (record_sta_failure()) {
                set_state(WifiState::Connecting);
                connect_sta();
            }
            break;
        }

        case WIFI_EVENT_AP_STACONNECTED:
            ESP_LOGI(TAG, "client collegato all'AP di configurazione");
            break;

        default:
            break;
    }
}

void WifiManager::handle_ip_event(int32_t id, void* data)
{
    if (id == IP_EVENT_STA_LOST_IP) {
        if (shutting_down_) return;
        {
            raii::Lock lock(mutex_);
            // DISCONNECTED already invalidated the address and owns its retry
            // budget. Its delayed LOST_IP must not count the outage twice.
            if (ip_addr_ == 0) return;
        }
        esp_netif_ip_info_t current_ip{};
        if (netif_sta_ != nullptr &&
            esp_netif_get_ip_info(netif_sta_, &current_ip) == ESP_OK &&
            current_ip.ip.addr != 0) {
            // DHCP may have reacquired an address while this event was queued.
            // Its GOT_IP event will publish the new address normally.
            return;
        }
        {
            raii::Lock lock(mutex_);
            ip_addr_ = 0;
        }
        xEventGroupClearBits(events_, kBitConnected);
        xEventGroupSetBits(events_, kBitFailed);
        // A DHCP lease can expire while the radio stays associated: there is
        // no DISCONNECTED event to exhaust retries and enable provisioning.
        // DHCP keeps retrying in IDF; expose the AP now and let the periodic
        // recovery source retry even if AP setup fails.
        fallback_needed_ = true;
        const esp_err_t err = start_ap();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "IP STA perso, avvio AP fallito: %s", esp_err_to_name(err));
            set_state(WifiState::Failed);
        }
        return;
    }
    if (id != IP_EVENT_STA_GOT_IP) {
        return;
    }

    const auto* event = static_cast<ip_event_got_ip_t*>(data);
    {
        raii::Lock lock(mutex_);
        ip_addr_ = event->ip_info.ip.addr;
        retries_ = 0;
    }
    xEventGroupClearBits(events_, kBitFailed);
    fallback_needed_ = false;
    stop_ap();

    char ip[16];
    ip_address(ip, sizeof(ip));
    ESP_LOGI(TAG, "connesso, IP %s", ip);

    set_state(WifiState::Connected);
    xEventGroupSetBits(events_, kBitConnected);
}

void WifiManager::set_state(WifiState state)
{
    WifiStateCallback cb = nullptr;
    void* ctx = nullptr;
    {
        raii::Lock lock(mutex_);
        if (state_ == state) return;
        state_ = state;
        // Coppia letta sotto lock e insieme: erano due campi nudi, e un
        // set_state_callback() concorrente poteva far chiamare un puntatore
        // aggiornato a meta'.
        cb = callback_;
        ctx = callback_ctx_;
    }
    // Il callback gira fuori dal lock: puo' rientrare nell'oggetto e non deve
    // poter bloccare il task degli eventi Wi-Fi tenendo il mutex.
    if (cb != nullptr) cb(state, ctx);
}

WifiState WifiManager::state() const
{
    raii::Lock lock(mutex_);
    return state_;
}

bool WifiManager::wait_connected(uint32_t timeout_ms) const
{
    if (events_ == nullptr) {
        return false;
    }
    const TickType_t ticks = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    const EventBits_t bits = xEventGroupWaitBits(events_, kBitConnected | kBitFailed, pdFALSE,
                                                 pdFALSE, ticks);
    return (bits & kBitConnected) != 0;
}

void WifiManager::ip_address(char* out, size_t out_len) const
{
    if (out == nullptr || out_len == 0) {
        return;
    }
    uint32_t addr = 0;
    { raii::Lock lock(mutex_); addr = ip_addr_; }
    std::snprintf(out, out_len, "%u.%u.%u.%u", static_cast<unsigned>(addr & 0xFF),
                  static_cast<unsigned>((addr >> 8) & 0xFF),
                  static_cast<unsigned>((addr >> 16) & 0xFF),
                  static_cast<unsigned>((addr >> 24) & 0xFF));
}

void WifiManager::set_state_callback(WifiStateCallback cb, void* ctx)
{
    raii::Lock lock(mutex_);
    callback_ = cb;
    callback_ctx_ = ctx;
}

}  // namespace watercontrol
