#pragma once

// Aggiornamento firmware over-the-air, con tre modi di innesco.
//
//   1. MANIFEST + INSTALL  -- il dispositivo legge periodicamente un JSON con
//      l'ultima versione disponibile; Home Assistant mostra il bottone
//      "Installa" e il comando arriva via MQTT.
//
//   2. URL DIRETTO         -- si pubblica su MQTT l'URL di un .bin e il
//      dispositivo lo scarica subito, senza passare dal manifest. Serve durante
//      lo sviluppo.
//
//   3. PUSH DAL BROWSER    -- si carica il .bin con una POST sul server HTTP del
//      dispositivo. E' l'unica via quando MQTT non c'e': Home Assistant giu',
//      oppure dispositivo in modalita' provisioning.
//
// FORMATO DEL MANIFEST
//
//   {"version": "1.1.0", "url": "http://host/watercontrol.bin"}
//
// ROLLBACK
//
// Con CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE il firmware appena installato parte
// in stato PENDING VERIFY. Se non viene confermato, al riavvio successivo il
// bootloader torna alla versione precedente.
//
// La conferma NON deve essere automatica: arrivare ad app_main non dimostra
// niente. Chi usa questo componente valuta un criterio applicativo -- per
// WaterControl "Wi-Fi connesso e contatore che risponde" -- e solo allora chiama
// confirm_running_image(). Se entro confirm_timeout_s il criterio non e'
// soddisfatto, si puo' forzare il ritorno indietro con rollback_and_reboot().

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "esp_err.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "wc_raii.hpp"

namespace watercontrol {

enum class OtaState : uint8_t {
    Idle,
    Checking,      // lettura del manifest in corso
    Downloading,   // scaricamento e scrittura sullo slot inattivo
    ReadyToReboot, // immagine scritta, in attesa del riavvio
    PendingVerify, // avviata dopo un OTA, non ancora confermata
    Failed,
};

const char* to_string(OtaState state);

struct OtaConfig {
    char manifest_url[160] = "";
    uint32_t check_interval_h = 24;   // 0 = nessun controllo periodico
    uint32_t http_timeout_ms = 20000;
    // Durata massima dell'intero scaricamento. http_timeout_ms copre la singola
    // read: un server che manda pochi byte ogni <20 s teneva la sessione aperta
    // senza limite, e con essa session_busy_: upload dal browser, manifest e
    // riavvio da /save rifiutati a tempo indeterminato. 0 = nessun limite.
    uint32_t download_deadline_ms = 900000;
    bool reboot_on_success = true;
};

struct OtaSnapshot {
    OtaState state = OtaState::Idle;
    int progress = 0;
    char latest_version[32] = "";
};

using OtaStateCallback = void (*)(OtaState state, int progress_percent, void* ctx);

// Interrogata prima di OGNI riavvio provocato dall'OTA (aggiornamento riuscito o
// rollback). Deve ritornare true solo quando resettare e' sicuro.
//
// Serve perche' esp_restart() non esegue alcun distruttore: un reset a meta'
// manovra della valvola lascerebbe i rele' in uno stato deciso dal caso, non
// dal firmware. L'applicazione la collega tipicamente a "valvola non in
// movimento e senza lavoro pendente". Il worker riprova ogni secondo finche'
// il consenso non arriva; non forza il reset su un timeout.
using RebootGuard = bool (*)(void* ctx);
using RebootCancel = void (*)(void* ctx);
// Final application barrier: recheck interlocks and perform the reset while
// holding their gate. Called under the OTA mutex; MUST NOT call OtaUpdater.
// ESP_ERR_INVALID_STATE means a new alarm/command revoked permission: retry.
// Successful reset does not return. Unlike guard/cancel, this callback owns the
// atomic check-and-reset operation; a guard alone cannot close that race.
using RebootCommit = esp_err_t (*)(bool rollback, void* ctx);

class OtaUpdater {
public:
    static constexpr size_t kVersionLen = 32;
    static constexpr size_t kUrlLen = 160;

    static std::unique_ptr<OtaUpdater> create(const OtaConfig& config);
    ~OtaUpdater();

    OtaUpdater(const OtaUpdater&) = delete;
    OtaUpdater& operator=(const OtaUpdater&) = delete;

    // --- innesco 1 e 2: scaricamento da URL ---
    // Non bloccanti: accodano il lavoro al task interno.
    esp_err_t start_from_url(const char* url);  // innesco 2
    esp_err_t check_manifest();                 // aggiorna latest_version()
    esp_err_t install_latest();                 // innesco 1, usa l'URL del manifest

    // --- innesco 3: push a blocchi dal server HTTP ---
    // Da chiamare in sequenza dall'handler POST. push_abort() e' sicuro in
    // qualunque momento e libera la sessione.
    esp_err_t push_begin(size_t total_bytes);
    esp_err_t push_write(const void* data, size_t len);
    esp_err_t push_finish();
    void push_abort();
    // Accoda il riavvio dopo la risposta HTTP. Rifiuta PENDING_VERIFY: solo
    // confirm_running_image(), dopo la verifica applicativa, puo' confermarla.
    esp_err_t request_reboot();

    // --- rollback ---
    // true se questa immagine e' stata avviata da un OTA e non e' confermata.
    bool pending_verify() const;
    // Conferma l'immagine corrente: da chiamare solo quando l'applicazione ha
    // verificato di funzionare davvero.
    esp_err_t confirm_running_image();
    // Accoda un rollback; il worker ricontrolla che l'immagine non sia confermata.
    void rollback_and_reboot();
    // true finche' un rollback richiesto e' in attesa o in esecuzione; torna
    // false anche se il worker vi rinuncia perche' il bootloader lo rifiuta.
    bool rollback_pending() const;

    // Versione compilata in questo binario (da CONFIG_APP_PROJECT_VER).
    static const char* running_version();
    // Versione annunciata dal manifest, vuota finche' non si e' controllato.
    void latest_version(char* out, size_t out_len) const;
    bool update_available() const;

    OtaState state() const;
    int progress() const;  // 0-100 durante Downloading, altrimenti 0
    OtaSnapshot snapshot() const;

    void set_state_callback(OtaStateCallback cb, void* ctx);
    void set_reboot_guard(RebootGuard guard, void* ctx, RebootCancel cancel = nullptr,
                          RebootCommit commit = nullptr);

private:
    OtaUpdater() = default;
    esp_err_t init(const OtaConfig& config);

    static void task_trampoline(void* arg);
    void task_main();

    esp_err_t fetch_manifest();
    esp_err_t download(const char* url);
    void set_state(OtaState state, int progress);

    // Emette la callback per uno stato gia' scritto sotto lock. I percorsi di
    // push aggiornano state_ direttamente (sono dentro sezioni critiche piu'
    // ampie) e senza questa non notificherebbero nulla. Chiamare SENZA il mutex.
    void emit_state(OtaState state, int progress);

    // Riporta il puntatore di boot sulla partizione in esecuzione dopo un upload
    // fallito o interrotto. Chiamare CON il mutex preso.
    void restore_boot_partition();
    void set_manifest_state(OtaState state, uint32_t generation);
    void process_reboot();

    // Prenotazione esclusiva della partizione di destinazione.
    //
    // I due percorsi di scrittura (download da URL, eseguito dal task interno;
    // upload web, eseguito dal task del server HTTP) chiamano entrambi
    // esp_ota_get_next_update_partition() e otterrebbero LA STESSA partizione.
    // Due esp_ota_begin() concorrenti sullo stesso settore corrompono
    // l'immagine in silenzio. Controllare state_ non basta: fra
    // start_from_url() e il momento in cui il task porta state_ a Downloading
    // c'e' una finestra in cui un upload web passerebbe i controlli.
    bool session_busy_ = false;
    uint32_t session_generation_ = 0;

    OtaConfig cfg_{};

    mutable raii::Mutex mutex_{};
    raii::BinarySemaphore task_exited_{};
    TaskHandle_t task_ = nullptr;
    std::atomic<bool> running_{false};
    bool check_pending_ = false;
    bool reboot_pending_ = false;
    // Riavvio rinviato: il guard ha negato troppo a lungo e la prenotazione del
    // worker e' rilasciata. Nuove scritture restano vietate fino al riavvio: a
    // immagine scritta la partizione di boot e' GIA' commutata: dimenticare il
    // riavvio non lascia il dispositivo sul vecchio firmware, lo lascia in attesa
    // di ripartire sul nuovo al primo reset qualunque -- watchdog, brownout,
    // black-out -- cioe' nell'istante meno controllato possibile, che e'
    // esattamente cio' che il guard esiste per evitare.
    bool reboot_deferred_ = false;
    bool rollback_pending_ = false;
    TickType_t reboot_requested_at_ = 0;

    OtaState state_ = OtaState::Idle;
    int progress_ = 0;

    char latest_version_[kVersionLen] = "";
    char latest_url_[kUrlLen] = "";
    char pending_url_[kUrlLen] = "";
    bool work_pending_ = false;

    // Sessione di push in corso (innesco 3).
    esp_ota_handle_t push_handle_ = 0;
    const esp_partition_t* push_partition_ = nullptr;
    size_t push_written_ = 0;
    size_t push_total_ = 0;
    bool push_active_ = false;
    // esp_ota_write in corso FUORI dal mutex (vedi push_write). Finche' e' vero
    // nessun altro percorso deve toccare push_handle_.
    bool push_writing_ = false;

    OtaStateCallback callback_ = nullptr;
    void* callback_ctx_ = nullptr;
    RebootGuard reboot_guard_ = nullptr;
    RebootCancel reboot_cancel_ = nullptr;
    RebootCommit reboot_commit_ = nullptr;
    void* reboot_guard_ctx_ = nullptr;
};

}  // namespace watercontrol
