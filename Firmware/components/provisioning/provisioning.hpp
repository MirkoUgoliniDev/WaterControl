#pragma once

// Server HTTP di configurazione, raggiungibile anche dalla LAN. Tutte le route
// richiedono Basic auth admin/admin_password. Serve i parametri, salva su NVS
// e richiede un riavvio al coordinatore OTA con barriera di sicurezza.
//
//   GET  /        pagina di configurazione precompilata
//   POST /save    salva e riavvia
//   GET  /status  stato in JSON, utile anche a impianto funzionante
//   GET  /csrf    token per client CLI autenticati (testo, no-store)
//   POST /update  upload del firmware (.bin) -- innesco 3 dell'OTA
//   POST /confirm conferma manuale di un'immagine PENDING_VERIFY
// Tutte le POST richiedono X-CSRF-Token; Origin, se presente, deve
// corrispondere all'Host HTTP. Il browser invia il token tramite fetch.
//
// /confirm esiste perche' la conferma via MQTT (ota/set CONFIRM) non e'
// raggiungibile proprio nel caso in cui serve di piu': broker giu' o firmware
// caricato dal browser con Home Assistant spento. Senza una via indipendente
// dal broker, quell'aggiornamento tornava indietro a ogni tentativo.
//
// L'upload passa da qui e non da un componente separato perche' e' l'unica via
// di aggiornamento quando MQTT non e' raggiungibile: Home Assistant giu', oppure
// dispositivo in provisioning senza Wi-Fi configurato.
//
// Il server e' posseduto dall'oggetto: httpd_stop() nel distruttore.

#include <memory>
#include <atomic>

#include "esp_err.h"
#include "esp_http_server.h"

#include "config_store.hpp"
#include "ota_update.hpp"

namespace watercontrol {

class ProvisioningServer {
public:
    // store e settings devono sopravvivere al server.
    // ota puo' essere nullptr: /save e /update rifiutano le operazioni prive
    // del coordinatore di aggiornamento/riavvio.
    static std::unique_ptr<ProvisioningServer> create(ConfigStore& store,
                                                      WaterControlSettings& settings,
                                                      OtaUpdater* ota = nullptr);
    ~ProvisioningServer();
    esp_err_t set_leak_enabled(bool enabled);
    // Same contract as set_leak_enabled(): writes only lk_close, ESP_ERR_TIMEOUT
    // while the portal holds the write lock for a /save.
    esp_err_t set_leak_auto_close(bool auto_close);
    // Salva o cancella (reason 0) l'allarme perdita agganciato; vedi
    // persist_leak_latch(). ESP_ERR_TIMEOUT se una transazione e' in corso.
    esp_err_t set_leak_latch(uint8_t reason);
    // Same contract for the valve-seized flag (persist_valve_seized()).
    esp_err_t set_valve_seized(bool seized);
    // Execute the final reboot while no settings transaction can begin. The
    // callback must not call set_leak_enabled() or another write operation.
    template <typename Callback>
    bool with_restart_barrier(Callback&& callback)
    {
        raii::Lock transaction(write_mutex_, std::try_to_lock);
        return transaction.owns_lock() && callback();
    }

    ProvisioningServer(const ProvisioningServer&) = delete;
    ProvisioningServer& operator=(const ProvisioningServer&) = delete;

private:
    ProvisioningServer(ConfigStore& store, WaterControlSettings& settings, OtaUpdater* ota)
        : store_(store), settings_(settings), ota_(ota)
    {
    }

    esp_err_t init();
    bool authenticate(httpd_req_t* req) const;
    bool authorize_write(httpd_req_t* req) const;

    static esp_err_t handle_root(httpd_req_t* req);
    static esp_err_t handle_csrf(httpd_req_t* req);
    static esp_err_t handle_save(httpd_req_t* req);
    static esp_err_t handle_status(httpd_req_t* req);
    static esp_err_t handle_update(httpd_req_t* req);
    static esp_err_t handle_confirm(httpd_req_t* req);

    ConfigStore& store_;
    mutable raii::Mutex settings_mutex_;
    raii::Mutex write_mutex_;  // Serializes complete NVS transactions; main uses try-lock.
    WaterControlSettings& settings_;
    OtaUpdater* ota_ = nullptr;
    httpd_handle_t server_ = nullptr;
    char csrf_token_[65]{};
    std::atomic<bool> stopping_{false};
};

}  // namespace watercontrol
