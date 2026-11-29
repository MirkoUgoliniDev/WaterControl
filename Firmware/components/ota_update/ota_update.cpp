#include "ota_update.hpp"
#include "manifest.hpp"

#include <cstdio>
#include <cstring>
#include <climits>
#include <new>
#include <utility>

#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_system.h"

namespace watercontrol {

namespace {

const char* TAG = "ota_update";

constexpr size_t kManifestLen = 512;

// Quanto si insiste con il guard di riavvio prima di rilasciare la sessione OTA.
constexpr uint32_t kRebootGuardTimeoutMs = 60000;
// Periodo con cui si ritenta un riavvio rinviato: raro, ma mai zero.
constexpr uint32_t kRebootRetryMs = 60000;

// Ownership remains local through every error/cancellation path. finish()
// consumes its SDK handle even on failure, so it must first be released.
struct HttpSession {
    esp_http_client_handle_t handle;
    ~HttpSession() { if (handle) esp_http_client_cleanup(handle); }
    HttpSession(const HttpSession&) = delete;
    HttpSession& operator=(const HttpSession&) = delete;
    explicit HttpSession(esp_http_client_handle_t h) : handle(h) {}
};
struct HttpsOtaSession {
    esp_https_ota_handle_t handle = nullptr;
    ~HttpsOtaSession() { if (handle) esp_https_ota_abort(handle); }
    HttpsOtaSession() = default;
    HttpsOtaSession(const HttpsOtaSession&) = delete;
    HttpsOtaSession& operator=(const HttpsOtaSession&) = delete;
};

}  // namespace

const char* to_string(OtaState state)
{
    switch (state) {
        case OtaState::Idle:          return "idle";
        case OtaState::Checking:      return "checking";
        case OtaState::Downloading:   return "downloading";
        case OtaState::ReadyToReboot: return "ready_to_reboot";
        case OtaState::PendingVerify: return "pending_verify";
        case OtaState::Failed:        return "failed";
    }
    return "invalid";
}

std::unique_ptr<OtaUpdater> OtaUpdater::create(const OtaConfig& config)
{
    std::unique_ptr<OtaUpdater> ota(new (std::nothrow) OtaUpdater());
    if (!ota || ota->init(config) != ESP_OK) {
        return nullptr;
    }
    return ota;
}

esp_err_t OtaUpdater::init(const OtaConfig& config)
{
    if (std::memchr(config.manifest_url, 0, sizeof(config.manifest_url)) == nullptr ||
        config.http_timeout_ms == 0 || config.http_timeout_ms > INT_MAX ||
        (config.manifest_url[0] && std::strncmp(config.manifest_url, "http://", 7) != 0 &&
         std::strncmp(config.manifest_url, "https://", 8) != 0)) return ESP_ERR_INVALID_ARG;
    cfg_ = config;

    if (!mutex_.valid() || !task_exited_.valid()) {
        return ESP_ERR_NO_MEM;
    }

    // Se siamo stati avviati da un OTA, lo stato iniziale lo dice.
    state_ = pending_verify() ? OtaState::PendingVerify : OtaState::Idle;

    const esp_partition_t* running = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "versione %s, partizione attiva '%s', stato %s", running_version(),
             running != nullptr ? running->label : "?", to_string(state_));

    running_ = true;
    if (xTaskCreate(&OtaUpdater::task_trampoline, "ota_update", 8192, this, 3, &task_) != pdPASS) {
        running_ = false;
        task_ = nullptr;
        ESP_LOGE(TAG, "creazione del task fallita");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

OtaUpdater::~OtaUpdater()
{
    if (!mutex_.valid()) return; // init failed before acquiring any resource
    TaskHandle_t task;
    {
        raii::Lock lock(mutex_);
        running_ = false;
        task = std::exchange(task_, nullptr);
        if (task) xTaskNotifyGive(task);
    }
    if (task) raii::task_join(task, task_exited_);
    push_abort();
    ESP_LOGI(TAG, "aggiornamento OTA rilasciato");
}

void OtaUpdater::task_trampoline(void* arg)
{
    static_cast<OtaUpdater*>(arg)->task_main();
}

void OtaUpdater::task_main()
{
    // Il controllo periodico non deve partire subito: all'avvio la rete puo'
    // non essere ancora pronta.
    TickType_t wait = pdMS_TO_TICKS(60000);

    while (running_) {
        ulTaskNotifyTake(pdTRUE, wait);
        if (!running_) {
            break;
        }

        bool do_work = false;
        bool is_check = false;
        char url[kUrlLen] = "";
        {
            raii::Lock lock(mutex_);
            if (work_pending_) {
                work_pending_ = false;
                do_work = true;
                is_check = false;
                std::snprintf(url, sizeof(url), "%s", pending_url_);
            } else if (check_pending_ && !session_busy_) {
                check_pending_ = false;
                do_work = true;
                is_check = true;
            }
        }

        if (do_work) {
            if (is_check) {
                fetch_manifest();  // sola lettura: non prenota la partizione
            } else {
                if (url[0] != 0) {
                    download(url);
                }
                // Rilascio della prenotazione in OGNI caso. Se download() e'
                // riuscito, process_reboot() gestira' il reset dopo questo
                // blocco; se e' fallito bisogna liberare la sessione.
                raii::Lock lock(mutex_);
                // Il criterio e' l'intenzione di riavviare, non lo stato: con
                // reboot_on_success disabilitato un download riuscito lasciava
                // ReadyToReboot senza reboot_pending_, e la sessione non veniva
                // piu' rilasciata da nessuno -- OTA morto fino a reset manuale.
                if (!reboot_pending_ && !rollback_pending_) session_busy_ = false;
            }
        } else if (cfg_.check_interval_h > 0 && cfg_.manifest_url[0] != '\0') {
            // Scaduta l'attesa senza comandi: controllo periodico.
            fetch_manifest();
        }

        process_reboot();
        const uint64_t interval_ticks = static_cast<uint64_t>(cfg_.check_interval_h) *
                                        3600u * configTICK_RATE_HZ;
        wait = cfg_.check_interval_h == 0 ? portMAX_DELAY :
            static_cast<TickType_t>(interval_ticks >= portMAX_DELAY ? portMAX_DELAY - 1 : interval_ticks);
        {
            raii::Lock lock(mutex_);
            if (reboot_pending_ || rollback_pending_ || (check_pending_ && !session_busy_))
                wait = pdMS_TO_TICKS(1000);
            else if (reboot_deferred_ && wait > pdMS_TO_TICKS(kRebootRetryMs))
                wait = pdMS_TO_TICKS(kRebootRetryMs);
        }
    }

    task_exited_.give();
    raii::task_exit_park();
}

// --- innesco 1 e 2 -----------------------------------------------------------

esp_err_t OtaUpdater::start_from_url(const char* url)
{
    if (url == nullptr || url[0] == '\0' || std::strlen(url) >= kUrlLen ||
        (std::strncmp(url, "http://", 7) != 0 && std::strncmp(url, "https://", 8) != 0)) {
        return ESP_ERR_INVALID_ARG;
    }
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(url); *p; ++p)
        if (*p <= 32) return ESP_ERR_INVALID_ARG;
    {
        raii::Lock lock(mutex_);
        if (!running_ || !task_ || session_busy_ || rollback_pending_ || pending_verify() ||
            state_ == OtaState::ReadyToReboot || reboot_deferred_) {
            ESP_LOGW(TAG, "aggiornamento gia' in corso");
            return ESP_ERR_INVALID_STATE;
        }
        // Si prenota subito, non quando il task arrivera' a Downloading:
        // altrimenti un upload web nel frattempo prenderebbe la stessa
        // partizione.
        session_busy_ = true;
        ++session_generation_;
        std::snprintf(pending_url_, sizeof(pending_url_), "%s", url);
        work_pending_ = true;
        xTaskNotifyGive(task_);
    }
    return ESP_OK;
}

esp_err_t OtaUpdater::check_manifest()
{
    if (cfg_.manifest_url[0] == '\0') {
        ESP_LOGW(TAG, "nessun manifest configurato");
        return ESP_ERR_INVALID_STATE;
    }
    {
        raii::Lock lock(mutex_);
        if (!running_ || !task_) return ESP_ERR_INVALID_STATE;
        check_pending_ = true;
        xTaskNotifyGive(task_);
    }
    return ESP_OK;
}

esp_err_t OtaUpdater::install_latest()
{
    char url[kUrlLen];
    {
        raii::Lock lock(mutex_);
        std::snprintf(url, sizeof(url), "%s", latest_url_);
    }

    if (url[0] == '\0') {
        ESP_LOGW(TAG, "nessuna versione nota: eseguire prima check_manifest()");
        return ESP_ERR_INVALID_STATE;
    }
    return start_from_url(url);
}

namespace {

// Il bundle di CA si allega solo se l'URL e' davvero https. Su http:// non serve
// a nulla e costa caro: aprire una sessione mbedTLS chiede ~16-20 KB contigui di
// DRAM interna (piu' il parsing del bundle), l'allocazione piu' grande del
// sistema. Ripetuta a ogni controllo manifest, e' anche la principale sorgente
// di frammentazione: dopo settimane l'OTA puo' fallire pur con memoria libera.
bool url_is_https(const char* url)
{
    return url != nullptr && std::strncmp(url, "https://", 8) == 0;
}

}  // namespace

esp_err_t OtaUpdater::fetch_manifest()
{
    uint32_t generation;
    {
        raii::Lock lock(mutex_);
        if (session_busy_) {
            check_pending_ = true;
            return ESP_ERR_INVALID_STATE;
        }
        generation = session_generation_;
    }
    set_manifest_state(OtaState::Checking, generation);
    ESP_LOGI(TAG, "controllo manifest: %s", cfg_.manifest_url);

    esp_http_client_config_t http{};
    http.url = cfg_.manifest_url;
    if (url_is_https(cfg_.manifest_url)) http.crt_bundle_attach = esp_crt_bundle_attach;
    http.timeout_ms = static_cast<int>(cfg_.http_timeout_ms);
    http.keep_alive_enable = false;

    HttpSession session(esp_http_client_init(&http));
    const auto client = session.handle;
    if (client == nullptr) {
        set_manifest_state(OtaState::Failed, generation);
        return ESP_FAIL;
    }

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "connessione al manifest fallita: %s", esp_err_to_name(err));
        set_manifest_state(OtaState::Failed, generation);
        return err;
    }

    const int64_t length = esp_http_client_fetch_headers(client);
    const int status = esp_http_client_get_status_code(client);
    char body[kManifestLen + 1];
    size_t read = 0;
    bool read_failed = false;
    // A successful read may be short. Drain buffered bytes as well as the
    // network, bounded by the manifest capacity and the configured read timeout.
    while (running_ && status == 200 && length >= 0 && read < kManifestLen) {
        const int n = esp_http_client_read(client, body + read,
                                           static_cast<int>(kManifestLen - read));
        if (n < 0) { read_failed = true; break; }
        if (n == 0) break;
        read += static_cast<size_t>(n);
        if (length > 0 && read >= static_cast<uint64_t>(length)) break;
    }
    const bool valid = running_ && !read_failed && length >= 0 && status == 200 &&
                       read > 0 && read < kManifestLen &&
                       (length == 0 || read == static_cast<uint64_t>(length)) &&
                       std::memchr(body, 0, read) == nullptr &&
                       esp_http_client_is_complete_data_received(client);
    if (!valid) {
        ESP_LOGE(TAG, "manifest HTTP invalido, incompleto o troppo lungo (status %d)", status);
        set_manifest_state(OtaState::Failed, generation);
        return ESP_ERR_INVALID_RESPONSE;
    }
    body[read] = '\0';

    char version[kVersionLen];
    char url[kUrlLen];
    if (!manifest::parse(body, version, sizeof(version), url, sizeof(url))) {
        ESP_LOGE(TAG, "manifest malformato: servono i campi \"version\" e \"url\"");
        set_manifest_state(OtaState::Failed, generation);
        return ESP_ERR_INVALID_RESPONSE;
    }

    {
        raii::Lock lock(mutex_);
        std::snprintf(latest_version_, sizeof(latest_version_), "%s", version);
        std::snprintf(latest_url_, sizeof(latest_url_), "%s", url);
    }

    const bool newer = std::strcmp(version, running_version()) != 0;
    ESP_LOGI(TAG, "installata %s, disponibile %s%s", running_version(), version,
             newer ? " -- aggiornamento disponibile" : " (nessuna novita')");

    set_manifest_state(pending_verify() ? OtaState::PendingVerify : OtaState::Idle, generation);
    return ESP_OK;
}

esp_err_t OtaUpdater::download(const char* url)
{
    ESP_LOGI(TAG, "scaricamento firmware da %s", url);
    set_state(OtaState::Downloading, 0);

    esp_http_client_config_t http{};
    http.url = url;
    if (url_is_https(url)) http.crt_bundle_attach = esp_crt_bundle_attach;
    http.timeout_ms = static_cast<int>(cfg_.http_timeout_ms);
    http.keep_alive_enable = true;

    esp_https_ota_config_t ota_cfg{};
    ota_cfg.http_config = &http;

    HttpsOtaSession session;
    esp_err_t err = esp_https_ota_begin(&ota_cfg, &session.handle);
    const auto handle = session.handle;
    if (err != ESP_OK || handle == nullptr) {
        ESP_LOGE(TAG, "esp_https_ota_begin fallita: %s", esp_err_to_name(err));
        set_state(OtaState::Failed, 0);
        return err != ESP_OK ? err : ESP_FAIL;
    }

    const int total = esp_https_ota_get_image_size(handle);
    int last_percent = -1;
    const TickType_t download_started = xTaskGetTickCount();

    while (running_) {
        err = esp_https_ota_perform(handle);
        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            break;
        }
        // Scadenza complessiva: ogni perform() e' limitata dal timeout di read,
        // ma un server che gocciola byte le supera tutte. Oltre la deadline la
        // sessione si chiude e la prenotazione viene rilasciata dal chiamante.
        if (cfg_.download_deadline_ms != 0 &&
            xTaskGetTickCount() - download_started > pdMS_TO_TICKS(cfg_.download_deadline_ms)) {
            ESP_LOGE(TAG, "scaricamento oltre %lu ms: interrotto",
                     static_cast<unsigned long>(cfg_.download_deadline_ms));
            set_state(OtaState::Failed, 0);
            return ESP_ERR_TIMEOUT;
        }
        // Uscita cooperativa: senza questo controllo il distruttore resta
        // bloccato su task_exited_ per tutta la durata del trasferimento. Un
        // server lento che invia pochi byte alla volta, sempre entro il timeout
        // di ogni singola read, terrebbe fermo lo spegnimento senza limite.
        if (!running_) {
            ESP_LOGW(TAG, "scaricamento annullato: componente in chiusura");
            set_state(OtaState::Failed, 0);
            return ESP_FAIL;
        }
        if (total > 0) {
            const int done = esp_https_ota_get_image_len_read(handle);
            const int percent = static_cast<int>((static_cast<int64_t>(done) * 100) / total);
            if (percent != last_percent) {
                last_percent = percent;
                set_state(OtaState::Downloading, percent);
            }
        }
    }

    if (!running_ || err != ESP_OK || !esp_https_ota_is_complete_data_received(handle)) {
        ESP_LOGE(TAG, "scaricamento incompleto: %s", esp_err_to_name(err));
        set_state(OtaState::Failed, 0);
        return err != ESP_OK ? err : ESP_FAIL;
    }

    err = esp_https_ota_finish(std::exchange(session.handle, nullptr));
    if (err != ESP_OK) {
        // ESP_ERR_OTA_VALIDATE_FAILED significa immagine non valida: lo slot
        // attivo e' comunque intatto, il dispositivo continua a funzionare.
        ESP_LOGE(TAG, "esp_https_ota_finish fallita: %s", esp_err_to_name(err));
        set_state(OtaState::Failed, 0);
        return err;
    }

    ESP_LOGW(TAG, "aggiornamento scritto, riavvio");
    set_state(OtaState::ReadyToReboot, 100);

    if (cfg_.reboot_on_success) {
        request_reboot();
    }
    return ESP_OK;
}

// --- innesco 3: push a blocchi ----------------------------------------------

esp_err_t OtaUpdater::push_begin(size_t total_bytes)
{
    {
        raii::Lock lock(mutex_);

        if (!running_) {
            ESP_LOGW(TAG, "componente in chiusura, upload rifiutato");
            return ESP_ERR_INVALID_STATE;
        }
        if (session_busy_ || rollback_pending_ || pending_verify()) {
            ESP_LOGW(TAG, "aggiornamento gia' in corso");
            return ESP_ERR_INVALID_STATE;
        }

        // ReadyToReboot va controllato a parte da session_busy_. In quello stato
        // esp_ota_set_boot_partition() ha GIA' commutato il puntatore di boot
        // sulla partizione passiva, ma la sessione puo' essere stata rilasciata
        // (download riuscito con reboot_on_success disattivato, oppure guard che
        // ha negato il riavvio oltre il timeout). Un upload accettato qui
        // otterrebbe da esp_ota_get_next_update_partition() esattamente quella
        // partizione e comincerebbe a cancellarla: al primo reset il bootloader
        // troverebbe l'immagine di avvio a meta'.
        if (state_ == OtaState::ReadyToReboot || reboot_deferred_) {
            ESP_LOGW(TAG, "immagine gia' pronta al riavvio: upload rifiutato");
            return ESP_ERR_INVALID_STATE;
        }

        push_partition_ = esp_ota_get_next_update_partition(nullptr);
        if (push_partition_ == nullptr) {
            ESP_LOGE(TAG, "nessuna partizione OTA disponibile: tabella partizioni sbagliata?");
            return ESP_ERR_NOT_FOUND;
        }

        if (total_bytes == 0 || total_bytes > push_partition_->size) {
            ESP_LOGE(TAG, "immagine da %u byte, la partizione '%s' ne contiene %lu",
                     static_cast<unsigned>(total_bytes), push_partition_->label,
                     static_cast<unsigned long>(push_partition_->size));
            return ESP_ERR_INVALID_SIZE;
        }

        const esp_err_t err = esp_ota_begin(push_partition_, OTA_WITH_SEQUENTIAL_WRITES,
                                            &push_handle_);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_begin fallita: %s", esp_err_to_name(err));
            push_partition_ = nullptr;
            return err;
        }

        session_busy_ = true;
        ++session_generation_;
        push_active_ = true;
        push_written_ = 0;
        push_total_ = total_bytes;
        state_ = OtaState::Downloading;
        progress_ = 0;

        ESP_LOGI(TAG, "upload avviato verso '%s', %u byte attesi", push_partition_->label,
                 static_cast<unsigned>(total_bytes));
    }

    // I percorsi di push scrivono state_ direttamente sotto il lock invece di
    // passare da set_state(), che e' l'unico punto che invoca la callback: per
    // tutta la durata di un upload dal browser on_ota_state() non partiva e
    // app.ota_busy restava false, quindi il LED non mostrava mai il pattern
    // "aggiornamento in corso, non togliere corrente" -- proprio nell'unico caso
    // in cui c'e' una persona davanti all'interruttore.
    emit_state(OtaState::Downloading, 0);
    return ESP_OK;
}

esp_err_t OtaUpdater::push_write(const void* data, size_t len)
{
    // La scrittura in flash (cancellazione di settore compresa, decine di ms)
    // avviene FUORI dal mutex: con il lock tenuto, il ciclo di sicurezza del main
    // si fermava su snapshot() a ogni chunk dell'upload dal browser. I percorsi
    // di push sono tutti sequenziali sul task httpd; il distruttore chiama
    // push_abort() solo dopo che il server e' gia' fermo. push_writing_ rende
    // comunque esplicito il vincolo: nessuno tocca l'handle durante la write.
    esp_ota_handle_t handle;
    uint32_t generation;
    {
        raii::Lock lock(mutex_);

        if (!push_active_ || push_writing_) {
            return ESP_ERR_INVALID_STATE;
        }

        if (data == nullptr || len > push_total_ - push_written_) {
            return ESP_ERR_INVALID_SIZE;
        }
        handle = push_handle_;
        generation = session_generation_;
        push_writing_ = true;
    }

    const esp_err_t err = esp_ota_write(handle, data, len);

    {
        raii::Lock lock(mutex_);
        push_writing_ = false;
        if (!push_active_ || generation != session_generation_) {
            // La sessione e' stata abortita nel frattempo: l'handle e' gia' chiuso.
            return ESP_ERR_INVALID_STATE;
        }
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write fallita: %s", esp_err_to_name(err));
            esp_ota_abort(push_handle_);
            push_active_ = false;
            push_handle_ = 0;
            session_busy_ = false;
            restore_boot_partition();
            state_ = OtaState::Failed;
            progress_ = 0;
        } else {
            push_written_ += len;
            if (push_total_ > 0) {
                progress_ = static_cast<int>((push_written_ * 100) / push_total_);
            }
        }
    }

    if (err != ESP_OK) {
        emit_state(OtaState::Failed, 0);
    }
    return err;
}

esp_err_t OtaUpdater::push_finish()
{
    bool failed = false;
    esp_err_t err = ESP_OK;

    {
        raii::Lock lock(mutex_);

        if (!push_active_ || push_writing_) {
            return ESP_ERR_INVALID_STATE;
        }

        if (push_written_ != push_total_) {
            esp_ota_abort(push_handle_);
            push_handle_ = 0;
            push_active_ = false;
            session_busy_ = false;
            restore_boot_partition();
            state_ = OtaState::Failed;
            failed = true;
            err = ESP_ERR_INVALID_SIZE;
        }
        // Validate and finish the SAME session under one lock: an abort followed
        // by a new push_begin must not replace the handle between these steps.
        if (!failed) {
            err = esp_ota_end(push_handle_);
            push_handle_ = 0;
            push_active_ = false;

            if (err != ESP_OK) {
                session_busy_ = false;
                ESP_LOGE(TAG, "immagine rifiutata: %s", esp_err_to_name(err));
                restore_boot_partition();
                state_ = OtaState::Failed;
                failed = true;
            } else {
                err = esp_ota_set_boot_partition(push_partition_);
                if (err != ESP_OK) {
                    session_busy_ = false;
                    ESP_LOGE(TAG, "esp_ota_set_boot_partition fallita: %s", esp_err_to_name(err));
                    state_ = OtaState::Failed;
                    failed = true;
                } else {
                    ESP_LOGW(TAG, "upload completato (%u byte), riavvio su '%s'",
                             static_cast<unsigned>(push_written_), push_partition_->label);
                    state_ = OtaState::ReadyToReboot;
                    progress_ = 100;
                }
            }
        }
        if (failed) progress_ = 0;
    }

    emit_state(failed ? OtaState::Failed : OtaState::ReadyToReboot, failed ? 0 : 100);
    return err;
}

void OtaUpdater::push_abort()
{
    {
        raii::Lock lock(mutex_);
        if (!push_active_) {
            return;
        }
        if (push_writing_) {
            // Non puo' accadere: i percorsi di push sono sequenziali sul task
            // httpd. Se accadesse, abortire l'handle sotto una write in corso
            // corromperebbe lo stato del driver: meglio lasciare la sessione.
            ESP_LOGE(TAG, "push_abort durante una scrittura: ignorato");
            return;
        }
        esp_ota_abort(push_handle_);
        push_handle_ = 0;
        push_active_ = false;
        session_busy_ = false;
        push_written_ = 0;
        restore_boot_partition();
        state_ = OtaState::Failed;
        progress_ = 0;
        ESP_LOGW(TAG, "upload interrotto");
    }

    emit_state(OtaState::Failed, 0);
}

// Riporta il puntatore di boot sulla partizione in esecuzione, solo se punta
// altrove.
//
// Un upload interrotto (browser chiuso, rete caduta, immagine troncata) lascia
// la partizione passiva a meta'. Di per se' non e' un problema -- si continua a
// girare su quella attiva -- ma se una sessione PRECEDENTE aveva gia' chiamato
// esp_ota_set_boot_partition() su quella stessa partizione, il puntatore di boot
// ci punta ancora: il primo reset qualunque (watchdog, black-out, comando
// dell'utente) avvia un'immagine mezza cancellata. Si esce da li' solo con il
// fallback del bootloader, che e' una rete di sicurezza, non un comportamento
// progettato.
//
// Chiamare con il mutex preso.
void OtaUpdater::restore_boot_partition()
{
    const esp_partition_t* running = esp_ota_get_running_partition();
    // Boot gia' sulla partizione in esecuzione (il caso normale: push_begin
    // rifiuta una sessione con un'immagine gia' scritta): non toccare otadata.
    // esp_ota_set_boot_partition(running) riscrive il settore attivo con stato
    // NEW, quindi il firmware buono ripartiva in pending verify al riavvio
    // successivo; e siccome esp_ota_begin ha cancellato l'altro settore, il
    // rollback non era piu' possibile e la verifica restava bloccata.
    if (running == nullptr || esp_ota_get_boot_partition() == running) {
        return;
    }
    const esp_err_t err = esp_ota_set_boot_partition(running);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ripristino della partizione di boot fallito: %s", esp_err_to_name(err));
    } else {
        ESP_LOGW(TAG, "partizione di boot riportata su '%s'", running->label);
    }
}

// Emette la callback di stato per un valore gia' scritto. Chiamare SENZA il
// mutex: la callback chiude la valvola e accende il LED, cioe' prende altri lock.
void OtaUpdater::emit_state(OtaState state, int progress)
{
    OtaStateCallback cb = nullptr;
    void* ctx = nullptr;
    {
        raii::Lock lock(mutex_);
        cb = callback_;
        ctx = callback_ctx_;
    }
    if (cb != nullptr) {
        cb(state, progress, ctx);
    }
}

// --- rollback ---------------------------------------------------------------

bool OtaUpdater::rollback_pending() const
{
    raii::Lock lock(mutex_);
    return rollback_pending_;
}

bool OtaUpdater::pending_verify() const
{
    const esp_partition_t* running = esp_ota_get_running_partition();
    if (running == nullptr) {
        return false;
    }
    esp_ota_img_states_t img_state;
    if (esp_ota_get_state_partition(running, &img_state) != ESP_OK) {
        return false;
    }
    return img_state == ESP_OTA_IMG_PENDING_VERIFY;
}

esp_err_t OtaUpdater::confirm_running_image()
{
    raii::Lock lock(mutex_);
    if (!pending_verify()) {
        return ESP_OK;  // gia' valida, oppure flashata via USB
    }

    const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "conferma immagine fallita: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "immagine %s confermata, rollback annullato", running_version());
    if (rollback_pending_ && !reboot_pending_) session_busy_ = false;
    rollback_pending_ = false;
    state_ = OtaState::Idle;
    progress_ = 0;
    return ESP_OK;
}

esp_err_t OtaUpdater::request_reboot()
{
    raii::Lock lock(mutex_);
    if (!running_ || !task_ || (session_busy_ && state_ != OtaState::ReadyToReboot))
        return ESP_ERR_INVALID_STATE;
    // A restart is not proof that the running firmware is healthy. Only the
    // explicit application health criterion may cancel bootloader rollback.
    if (pending_verify()) return ESP_ERR_INVALID_STATE;
    reboot_deferred_ = false;
    session_busy_ = true;
    ++session_generation_;
    reboot_pending_ = true;
    reboot_requested_at_ = xTaskGetTickCount();
    xTaskNotifyGive(task_);
    return ESP_OK;
}

void OtaUpdater::rollback_and_reboot()
{
    raii::Lock lock(mutex_);
    if (!running_ || !task_ || !pending_verify()) return;
    rollback_pending_ = true;
    session_busy_ = true;
    ++session_generation_;
    reboot_requested_at_ = xTaskGetTickCount();
    xTaskNotifyGive(task_);
}

void OtaUpdater::process_reboot()
{
    RebootGuard guard;
    RebootCancel cancel;
    RebootCommit commit;
    void* guard_ctx;
    uint32_t generation;
    {
        raii::Lock lock(mutex_);
        if (!running_) return;
        if (rollback_pending_ && !pending_verify()) {
            rollback_pending_ = false;
            if (!reboot_pending_) session_busy_ = false;
        }
        if (!reboot_pending_ && !rollback_pending_ && !reboot_deferred_) return;
        if (xTaskGetTickCount() - reboot_requested_at_ < pdMS_TO_TICKS(1000)) return;
        guard = reboot_guard_;
        cancel = reboot_cancel_;
        commit = reboot_commit_;
        guard_ctx = reboot_guard_ctx_;
        generation = session_generation_;
    }

    // Both callbacks may call public accessors. Never invoke either while
    // holding mutex_; the cancel must also match the guard/context just called.
    const bool granted = !guard || guard(guard_ctx);
    bool cancel_guard = false;
    {
        raii::Lock lock(mutex_);
        if (rollback_pending_ && !pending_verify()) {
            rollback_pending_ = false;
            if (!reboot_pending_) session_busy_ = false;
        }
        if (!running_ || generation != session_generation_ ||
            (!reboot_pending_ && !rollback_pending_ && !reboot_deferred_)) {
            cancel_guard = true;
        } else if (!granted) {
            if (reboot_pending_ && !rollback_pending_ &&
                xTaskGetTickCount() - reboot_requested_at_ >= pdMS_TO_TICKS(kRebootGuardTimeoutMs)) {
                ESP_LOGW(TAG, "riavvio rinviato: consenso non disponibile");
                reboot_pending_ = false;
                reboot_deferred_ = true;
                reboot_requested_at_ = xTaskGetTickCount();
                session_busy_ = false;
                cancel_guard = true;
            }
        } else if (push_active_ || work_pending_) {
            cancel_guard = true;
        } else {
            const bool rollback = rollback_pending_;
            esp_err_t err;
            if (commit) err = commit(rollback, guard_ctx);
            else if (rollback) err = esp_ota_mark_app_invalid_rollback_and_reboot();
            else { esp_restart(); err = ESP_FAIL; }
            // The final barrier can revoke a previously granted reservation.
            // Keep the request for the next iteration, but release its guard.
            if (err != ESP_ERR_INVALID_STATE) {
                ESP_LOGE(TAG, "riavvio/rollback non eseguito: %s", esp_err_to_name(err));
                if (rollback) {
                    rollback_pending_ = false;
                    if (!reboot_pending_) session_busy_ = false;
                }
            }
            cancel_guard = true;
        }
    }
    if (cancel_guard && cancel) cancel(guard_ctx);
}

const char* OtaUpdater::running_version()
{
    const esp_app_desc_t* desc = esp_app_get_description();
    return desc != nullptr ? desc->version : "sconosciuta";
}

void OtaUpdater::latest_version(char* out, size_t out_len) const
{
    if (out == nullptr || out_len == 0) {
        return;
    }
    raii::Lock lock(mutex_);
    std::snprintf(out, out_len, "%s", latest_version_);
}

bool OtaUpdater::update_available() const
{
    raii::Lock lock(mutex_);
    return latest_version_[0] != '\0' && std::strcmp(latest_version_, running_version()) != 0;
}

OtaState OtaUpdater::state() const
{
    raii::Lock lock(mutex_);
    return state_;
}

int OtaUpdater::progress() const
{
    raii::Lock lock(mutex_);
    return progress_;
}

OtaSnapshot OtaUpdater::snapshot() const
{
    raii::Lock lock(mutex_);
    OtaSnapshot value;
    value.state = state_;
    value.progress = progress_;
    std::snprintf(value.latest_version, sizeof(value.latest_version), "%s", latest_version_);
    return value;
}

void OtaUpdater::set_reboot_guard(RebootGuard guard, void* ctx, RebootCancel cancel,
                                 RebootCommit commit)
{
    raii::Lock lock(mutex_);
    reboot_guard_ = guard;
    reboot_guard_ctx_ = ctx;
    ++session_generation_; // invalidate a guard currently running outside the lock
    reboot_cancel_ = cancel;
    reboot_commit_ = commit;
}

void OtaUpdater::set_state_callback(OtaStateCallback cb, void* ctx)
{
    raii::Lock lock(mutex_);
    callback_ = cb;
    callback_ctx_ = ctx;
}

void OtaUpdater::set_manifest_state(OtaState state, uint32_t generation)
{
    // A check started before an upload must never overwrite its state, including
    // a completed upload waiting for reboot or an upload which failed meanwhile.
    //
    // ReadyToReboot va controllato a parte da session_busy_: quando il guard nega
    // il riavvio oltre kRebootGuardTimeoutMs, process_reboot() rilascia la
    // sessione ma l'immagine resta scritta e valida nella partizione passiva. Con
    // session_busy_ tornato false, il primo controllo periodico del manifest
    // riportava lo stato a Checking/Idle: Home Assistant mostrava "idle" con un
    // aggiornamento pronto, e nessuno sapeva piu' che bastava ripetere il riavvio.
    raii::Lock lock(mutex_);
    if (session_busy_ || state_ == OtaState::ReadyToReboot ||
        generation != session_generation_) {
        return;
    }
    state_ = state;
    progress_ = 0;
}

void OtaUpdater::set_state(OtaState state, int progress)
{
    OtaStateCallback cb = nullptr;
    void* ctx = nullptr;

    {
        raii::Lock lock(mutex_);
        if (state_ == state && progress_ == progress) {
            return;
        }
        state_ = state;
        progress_ = progress;
        cb = callback_;
        ctx = callback_ctx_;
    }

    if (cb != nullptr) {
        cb(state, progress, ctx);
    }
}

}  // namespace watercontrol
