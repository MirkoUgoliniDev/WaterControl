#include "valve_3point.hpp"

#include <new>

#include "esp_log.h"
#include "esp_task_wdt.h"

namespace watercontrol {

namespace {

const char* TAG = "valve_3point";

// Periodo di campionamento del micro ausiliario durante la manovra.
constexpr uint32_t kPollMs = 20;

// Sentinella per "micro ausiliario non ancora visto". Con 0 si confondeva con
// "visto a t=0": irraggiungibile oggi perche' il primo campionamento avviene
// dopo kPollMs, ma la distinzione non deve dipendere da quel dettaglio.
constexpr uint32_t kAuxNotSeen = UINT32_MAX;

inline uint32_t ticks_to_ms(TickType_t ticks)
{
    return static_cast<uint32_t>(ticks) * portTICK_PERIOD_MS;
}

}  // namespace

const char* to_string(ValveState state)
{
    switch (state) {
        case ValveState::Unknown: return "unknown";
        case ValveState::Closed:  return "closed";
        case ValveState::Open:    return "open";
        case ValveState::Opening: return "opening";
        case ValveState::Closing: return "closing";
        case ValveState::Fault:   return "fault";
    }
    return "invalid";
}

const char* to_string(ValveTarget target)
{
    return target == ValveTarget::Open ? "open" : "closed";
}

const char* to_string(ValveFeedback feedback)
{
    switch (feedback) {
        case ValveFeedback::Unavailable:   return "unavailable";
        case ValveFeedback::Settling:      return "settling";
        case ValveFeedback::OpenSide:      return "open_side";
        case ValveFeedback::NotOpenSide:   return "not_open_side";
        case ValveFeedback::BothActive:    return "both_active";
        case ValveFeedback::NeitherActive: return "neither_active";
    }
    return "invalid";
}

const char* to_string(ValveExercise exercise)
{
    switch (exercise) {
        case ValveExercise::Never:   return "never";
        case ValveExercise::Running: return "running";
        case ValveExercise::Ok:      return "ok";
        case ValveExercise::Seized:  return "seized";
        case ValveExercise::Aborted: return "aborted";
    }
    return "invalid";
}

esp_err_t ValveConfig::validate() const
{
    if (task_stack < 2048 || task_priority >= configMAX_PRIORITIES ||
        (task_core != tskNO_AFFINITY && (task_core < 0 || task_core >= portNUM_PROCESSORS))) {
        ESP_LOGE(TAG, "stack/priorita'/core task non validi");
        return ESP_ERR_INVALID_ARG;
    }
    if (!GPIO_IS_VALID_OUTPUT_GPIO(dir_gpio) || !GPIO_IS_VALID_OUTPUT_GPIO(enable_gpio)) {
        ESP_LOGE(TAG, "dir_gpio/enable_gpio non validi come uscite");
        return ESP_ERR_INVALID_ARG;
    }
    if (dir_gpio == enable_gpio) {
        ESP_LOGE(TAG, "dir_gpio e enable_gpio devono essere pin distinti");
        return ESP_ERR_INVALID_ARG;
    }
    for (const gpio_num_t pin : {aux_gpio, aux_complement_gpio}) {
        if (pin != GPIO_NUM_NC &&
            (!GPIO_IS_VALID_GPIO(pin) || pin == dir_gpio || pin == enable_gpio)) {
            ESP_LOGE(TAG, "GPIO feedback non valido o in conflitto con i rele");
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (aux_complement_gpio != GPIO_NUM_NC &&
        (aux_gpio == GPIO_NUM_NC || aux_complement_gpio == aux_gpio)) {
        ESP_LOGE(TAG, "il feedback complementare richiede due ingressi distinti");
        return ESP_ERR_INVALID_ARG;
    }
    if (feedback_settle_ms < kPollMs || feedback_settle_ms >= travel_ms) {
        ESP_LOGE(TAG, "feedback_settle_ms deve essere >= poll e < travel_ms");
        return ESP_ERR_INVALID_ARG;
    }
    if (travel_ms == 0) {
        ESP_LOGE(TAG, "travel_ms deve essere > 0");
        return ESP_ERR_INVALID_ARG;
    }
    if (timeout_ms <= travel_ms + static_cast<uint64_t>(close_margin_ms)) {
        ESP_LOGE(TAG, "timeout_ms (%lu) deve superare travel_ms + close_margin_ms",
                 static_cast<unsigned long>(timeout_ms));
        return ESP_ERR_INVALID_ARG;
    }
    if (aux_to_full_open_ms >= travel_ms) {
        ESP_LOGE(TAG, "aux_to_full_open_ms deve essere < travel_ms");
        return ESP_ERR_INVALID_ARG;
    }
    // L'esercizio deve poter vedere il micro stabile (filtro + un poll) e non
    // deve mai arrivare a una chiusura completa.
    if (exercise_close_max_ms < feedback_settle_ms + kPollMs || exercise_close_max_ms >= travel_ms) {
        ESP_LOGE(TAG, "exercise_close_max_ms deve stare fra feedback_settle_ms + poll e travel_ms");
        return ESP_ERR_INVALID_ARG;
    }
    if (settle_ms < kPollMs || settle_ms > 1000 || timeout_ms > 3600000 ||
        min_cycle_ms > 3600000) {
        ESP_LOGE(TAG, "tempi rele/manovra fuori dai limiti supportati");
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

std::unique_ptr<ValveActuator> ValveActuator::create(const ValveConfig& config)
{
    if (config.validate() != ESP_OK) {
        return nullptr;
    }

    // new nudo perche' il costruttore e' privato; il puntatore viene subito
    // affidato allo unique_ptr, quindi un init() fallito distrugge l'oggetto e
    // rilascia i GPIO gia' configurati.
    std::unique_ptr<ValveActuator> valve(new (std::nothrow) ValveActuator());
    if (!valve) return nullptr;
    if (valve->init(config) != ESP_OK) {
        return nullptr;
    }
    return valve;
}

esp_err_t ValveActuator::init(const ValveConfig& config)
{
    cfg_ = config;

    if (!mutex_.valid() || !idle_.valid() || !task_exited_.valid()) {
        ESP_LOGE(TAG, "allocazione primitive FreeRTOS fallita");
        return ESP_ERR_NO_MEM;
    }

    // Enable per primo: finche' K2 e' a riposo il selettore K1 commuta a vuoto.
    esp_err_t err = enable_.configure(cfg_.enable_gpio, cfg_.relay_active_high);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "configurazione enable_gpio %d fallita: %s",
                 static_cast<int>(cfg_.enable_gpio), esp_err_to_name(err));
        return err;
    }

    err = dir_.configure(cfg_.dir_gpio, cfg_.relay_active_high);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "configurazione dir_gpio %d fallita: %s",
                 static_cast<int>(cfg_.dir_gpio), esp_err_to_name(err));
        return err;
    }

    if (cfg_.aux_gpio != GPIO_NUM_NC) {
        err = aux_.configure(cfg_.aux_gpio, cfg_.aux_active_high);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "configurazione aux_gpio %d fallita: %s",
                     static_cast<int>(cfg_.aux_gpio), esp_err_to_name(err));
            return err;
        }
    }

    if (cfg_.aux_complement_gpio != GPIO_NUM_NC) {
        err = aux_complement_.configure(cfg_.aux_complement_gpio, cfg_.aux_active_high);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "configurazione feedback complementare GPIO%d fallita: %s",
                     static_cast<int>(cfg_.aux_complement_gpio), esp_err_to_name(err));
            return err;
        }
    }

    // Il micro indica un lato della soglia, non il raggiungimento del fine corsa.
    // Neppure due contatti concordi permettono di ricostruire la posizione al boot.
    state_ = ValveState::Unknown;
    sample_feedback();

    idle_.give();  // a riposo wait_idle() non deve bloccare
    running_ = true;

    BaseType_t created;
    if (cfg_.task_core == tskNO_AFFINITY) {
        created = xTaskCreate(&ValveActuator::task_trampoline, "valve_3point",
                              cfg_.task_stack, this, cfg_.task_priority, &task_);
    } else {
        created = xTaskCreatePinnedToCore(&ValveActuator::task_trampoline, "valve_3point",
                                          cfg_.task_stack, this, cfg_.task_priority,
                                          &task_, cfg_.task_core);
    }

    if (created != pdPASS) {
        running_ = false;
        task_ = nullptr;
        ESP_LOGE(TAG, "creazione del task fallita");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "pronto: dir=GPIO%d enable=GPIO%d aux=%s corsa=%lu ms stato=%s",
             static_cast<int>(cfg_.dir_gpio), static_cast<int>(cfg_.enable_gpio),
             aux_.present() ? "presente" : "assente",
             static_cast<unsigned long>(cfg_.travel_ms), to_string(state()));

    return ESP_OK;
}

ValveActuator::~ValveActuator()
{
    TaskHandle_t task = nullptr;
    if (mutex_.valid()) {
        raii::Lock lock(mutex_);
        running_ = false;
        abort_ = true;
        // Staccare prima del join impedisce notifiche verso il TCB cancellato.
        task = task_;
        task_ = nullptr;
    }
    if (task != nullptr) {
        xTaskNotifyGive(task);
        raii::task_join(task, task_exited_);
    }

    // Ordine esplicito: prima si toglie corrente al motore, poi si rilascia il
    // selettore. I distruttori di GpioOut lo rifarebbero comunque, ma l'ordine
    // di distruzione dei membri non e' il criterio giusto per la sicurezza.
    //
    // La pausa fra le due scritture e' la stessa di drive_idle() e serve per lo
    // stesso motivo: la bobina di K2 impiega 5-10 ms a rilasciare i contatti, e
    // commutare K1 prima che li abbia rilasciati significa farlo sotto carico.
    // Qui il task e' gia' terminato, quindi i pin sono normalmente gia' a riposo
    // e le due set() non fanno nulla -- ma la sequenza corretta non deve
    // dipendere da quella circostanza.
    enable_.set(false);
    vTaskDelay(pdMS_TO_TICKS(cfg_.settle_ms));
    dir_.set(false);

    ESP_LOGI(TAG, "attuatore rilasciato, rele' a riposo");
}

void ValveActuator::task_trampoline(void* arg)
{
    static_cast<ValveActuator*>(arg)->task_main();
}

void ValveActuator::task_main()
{
    // Sotto task watchdog: questo task esegue la chiusura di emergenza. Prima
    // era sorvegliato il solo ciclo di sicurezza del main; un blocco qui (mutex,
    // bug futuro) avrebbe reso l'allarme perdita inefficace senza alcun reset.
    // Il periodo e' 20 ms contro i 30 s del TWDT: feed_watchdog() si chiama a
    // ogni giro e dentro ogni attesa a fette di run_manoeuvre().
    watchdog_subscribed_ = esp_task_wdt_add(nullptr) == ESP_OK;
    if (!watchdog_subscribed_) {
        ESP_LOGW(TAG, "task watchdog non disponibile: attuatore non sorvegliato");
    }

    while (true) {
        // Sorveglia entrambi gli ingressi anche quando il motore e' fermo.
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kPollMs));
        feed_watchdog();

        if (!running_) {
            break;
        }

        sample_feedback();

        bool have_work = false;
        bool forced = false;
        bool exercise = false;
        ValveTarget target = ValveTarget::Closed;
        {
            raii::Lock lock(mutex_);
            if (pending_ && running_ && pending_exercise_) {
                // Esercizio: le condizioni di request() si ricontrollano qui, al
                // momento della presa in carico. Una sola chiusura parziale da
                // una posizione aperta e confermata, mai da altre.
                pending_ = false;
                pending_force_ = false;
                pending_exercise_ = false;
                if (state_ == ValveState::Open && feedback_ == ValveFeedback::OpenSide &&
                    !feedback_fault_) {
                    exercise = true;
                    have_work = true;
                    target = ValveTarget::Open;  // posizione finale
                    manoeuvre_active_ = true;
                    active_target_ = ValveTarget::Open;
                    active_force_ = false;
                    active_exercise_ = true;
                    abort_ = false;
                } else {
                    ESP_LOGI(TAG, "esercizio scartato nello stato %s, feedback %s",
                             to_string(state_), to_string(feedback_));
                    idle_.give();
                }
            } else if (pending_ && running_) {
                const ValveTarget wanted = pending_target_;
                forced = pending_force_;
                pending_ = false;
                pending_force_ = false;

                // Il filtro "gia' a target" va riapplicato QUI. Quando request()
                // lo ha valutato, state_ era Opening/Closing della manovra
                // precedente e non poteva dire nulla di utile: un comando
                // duplicato (retain MQTT riapplicato alla riconnessione, doppio
                // click) passava il filtro e faceva ripartire il motore per una
                // corsa intera contro il fine corsa interno.
                const bool already =
                    (wanted == ValveTarget::Open && state_ == ValveState::Open) ||
                    (wanted == ValveTarget::Closed && state_ == ValveState::Closed);

                // In Fault si accetta solo la chiusura: e' la direzione sicura, e
                // negarla lasciava la valvola aperta proprio durante un allarme
                // senza chiusura automatica.
                if (forced || (!already && (state_ != ValveState::Fault ||
                                            wanted == ValveTarget::Closed))) {
                    target = wanted;
                    have_work = true;
                    manoeuvre_active_ = true;
                    active_target_ = wanted;
                    active_force_ = forced;
                    // L'azzeramento di abort_ avviene sotto lo stesso mutex che
                    // request()/stop() usano per alzarlo: cosi' una richiesta di
                    // interruzione non puo' finire nella finestra fra la presa in
                    // carico e l'inizio effettivo della manovra ed essere persa.
                    abort_ = false;
                } else {
                    ESP_LOGI(TAG, "manovra verso %s scartata nello stato %s",
                             to_string(wanted), to_string(state_));
                    // Nessuno completera' la manovra: il semaforo va restituito
                    // qui, altrimenti wait_idle() resterebbe appeso.
                    idle_.give();
                }
            }
        }

        if (have_work) {
            if (exercise) {
                run_exercise();
            } else {
                run_manoeuvre(target, forced);
            }
            raii::Lock lock(mutex_);
            manoeuvre_active_ = false;
            active_force_ = false;
            active_exercise_ = false;
            if (!pending_) idle_.give();
        }
    }

    drive_idle();
    // Prima di parcheggiare: un task cancellato mentre e' ancora iscritto al
    // TWDT lascia una voce orfana che scade e manda in panic il sistema.
    if (watchdog_subscribed_) esp_task_wdt_delete(nullptr);
    task_exited_.give();
    // Da qui in poi non si tocca piu' `this`: il distruttore puo' essere gia'
    // rientrato dopo la take() sul semaforo. Il parcheggio (invece
    // dell'autocancellazione) fa si' che sia il distruttore a cancellare il
    // task, dopo aver verificato che sia davvero uscito dal kernel.
    raii::task_exit_park();
}

void ValveActuator::drive_idle()
{
    enable_.set(false);
    vTaskDelay(pdMS_TO_TICKS(cfg_.settle_ms));
    dir_.set(false);
}

void ValveActuator::feed_watchdog()
{
    if (watchdog_subscribed_) esp_task_wdt_reset();
}

void ValveActuator::run_manoeuvre(ValveTarget target, bool forced, bool after_exercise)
{
    // Lo stato si annuncia PRIMA della pausa: durante quei due secondi
    // manoeuvre_active_ era gia' true ma state() rispondeva ancora con il valore
    // vecchio e is_moving() diceva false, cioe' la telemetria poteva pubblicare
    // "open" con una chiusura di emergenza gia' presa in carico.
    // Dopo la chiusura parziale di un esercizio lo stato corrente e' Closing e la
    // sfera e' a meta' corsa: se la riapertura non parte, la posizione e' ignota.
    const ValveState before = after_exercise ? ValveState::Unknown : state();
    set_state(target == ValveTarget::Open ? ValveState::Opening : ValveState::Closing);

    // Pausa minima fra manovre: il motore sincrono non va ciclato di continuo.
    // Una manovra forzata la salta: e' una chiusura di emergenza, e due secondi
    // d'acqua costano piu' di un ciclo motore in piu'. Per le altre si aspetta a
    // fette, per non restare sordi a un abort per l'intera pausa.
    if (!forced) {
        const uint32_t since_last = ticks_to_ms(xTaskGetTickCount() - last_manoeuvre_end_);
        if (last_manoeuvre_end_ != 0 && since_last < cfg_.min_cycle_ms) {
            uint32_t remaining = cfg_.min_cycle_ms - since_last;
            while (remaining > 0 && !abort_) {
                const uint32_t slice = remaining < kPollMs ? remaining : kPollMs;
                vTaskDelay(pdMS_TO_TICKS(slice));
                feed_watchdog();
                remaining -= slice;
            }
        }
    }

    // Un abort arrivato prima di eccitare i rele' esce senza toccarli. Prima si
    // arrivava comunque ad alimentare il motore nella direzione sbagliata per il
    // tempo di un poll, e ad aggiornare last_manoeuvre_end_, che imponeva
    // un'altra pausa piena alla chiusura di emergenza che seguiva.
    if (abort_) {
        ESP_LOGW(TAG, "manovra verso %s annullata prima dell'avvio", to_string(target));
        set_state(before);  // la valvola non si e' mossa: lo stato e' quello di prima
        return;
    }

    ESP_LOGI(TAG, "manovra -> %s", to_string(target));

    // --- sequenza break-before-make ---
    // 1. sgancia l'enable: il selettore deve commutare senza corrente
    enable_.set(false);
    vTaskDelay(pdMS_TO_TICKS(cfg_.settle_ms));
    // 2. seleziona la direzione a vuoto
    dir_.set(target == ValveTarget::Open);
    vTaskDelay(pdMS_TO_TICKS(cfg_.settle_ms));

    // Ultimo controllo prima di dare corrente. I due settle sopra durano insieme
    // 2*settle_ms (40 ms con i default) e il controllo precedente e' a monte di
    // entrambi: una chiusura di emergenza che arrivava in quella finestra non
    // impediva l'eccitazione, e il motore partiva comunque nella direzione
    // sbagliata fino al poll successivo. I rele' sono gia' a riposo qui, quindi
    // basta uscire senza toccarli.
    bool aborted_before_enable = false;
    {
        // request()/stop() pubblicano abort_ sotto questo stesso mutex. Il
        // controllo e l'abilitazione devono essere indivisibili anche su SMP:
        // altrimenti una chiusura forzata puo' essere accettata dopo il check
        // e prima della scrittura GPIO, e il motore parte comunque in apertura.
        raii::Lock lock(mutex_);
        aborted_before_enable = abort_;
        if (!aborted_before_enable) enable_.set(true);
    }
    if (aborted_before_enable) {
        ESP_LOGW(TAG, "manovra verso %s annullata durante la commutazione", to_string(target));
        dir_.set(false);
        set_state(before);
        return;
    }

    // Lato del micro alla partenza: se a fine corsa e' cambiato, la sfera si e'
    // mossa davvero e un'eventuale segnalazione di valvola bloccata decade.
    const ValveFeedback feedback_at_start = snapshot().feedback;
    const TickType_t started = xTaskGetTickCount();
    uint32_t aux_seen_ms = kAuxNotSeen;
    Progress progress = Progress::Running;

    while (progress == Progress::Running) {
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
        feed_watchdog();

        if (abort_) {
            ESP_LOGW(TAG, "manovra interrotta");
            break;
        }

        const uint32_t elapsed = ticks_to_ms(xTaskGetTickCount() - started);
        if (elapsed > cfg_.timeout_ms) {
            ESP_LOGE(TAG, "timeout dopo %lu ms in %s",
                     static_cast<unsigned long>(elapsed), to_string(target));
            progress = Progress::Fault;
            break;
        }

        sample_feedback();
        progress = evaluate(target, elapsed, aux_seen_ms, forced);
    }

    // 4. si toglie sempre corrente, qualunque sia l'esito. I fine corsa interni
    //    avrebbero gia' interrotto il motore, ma diseccitare i rele' risparmia
    //    corrente e allunga la vita dei contatti.
    drive_idle();
    last_manoeuvre_end_ = xTaskGetTickCount();

    if (abort_) {
        set_state(ValveState::Unknown);
    } else if (progress == Progress::Fault) {
        set_state(ValveState::Fault);
    } else {
        const ValveState result = completed_state(target);
        const ValveFeedback feedback_at_end = snapshot().feedback;
        const bool side_known = feedback_at_start == ValveFeedback::OpenSide ||
                                feedback_at_start == ValveFeedback::NotOpenSide;
        if (result != ValveState::Unknown && side_known && feedback_at_end != feedback_at_start) {
            raii::Lock lock(mutex_);
            if (seized_) ESP_LOGI(TAG, "il micro ha commutato: segnalazione di valvola bloccata azzerata");
            seized_ = false;
        }
        set_state(result);
        ESP_LOGI(TAG, "manovra terminata: target=%s stato=%s", to_string(target), to_string(result));
    }

    // Misura del picco di stack, una volta: questo e' il percorso piu' profondo
    // del task (manovra + callback di stato + log). Serve a dimensionare
    // task_stack su dati, non su stime.
    if (!stack_reported_) {
        stack_reported_ = true;
        ESP_LOGI(TAG, "stack libero minimo del task valvola: %u byte",
                 static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)));
    }
}

void ValveActuator::set_exercise(ValveExercise result, bool seized_known, bool seized)
{
    raii::Lock lock(mutex_);
    exercise_ = result;
    if (seized_known) seized_ = seized;
}

// Ciclo di esercizio anti-grippaggio. Una valvola a sfera ferma per mesi si
// incrosta e puo' non muoversi il giorno in cui serve chiuderla per una perdita.
// Qui la si chiude solo quanto basta perche' il micro ausiliario (che commuta
// all'80 % di apertura) passi sul lato "non aperta": e' la prova che la sfera si
// e' mossa, senza mai interrompere l'acqua. Poi si riapre con la manovra
// ordinaria, che usa lo stesso micro per completare la corsa.
//
// Sicurezza: active_target_ resta Open e active_force_ false per tutto il ciclo,
// quindi una chiusura forzata (allarme perdita) alza abort_ e lo interrompe
// subito, come qualunque altra manovra di apertura. Anche una chiusura ordinaria
// lo interrompe (active_exercise_, vedi request()): chiudere e' la direzione
// sicura e non deve aspettare una riapertura completa.
//
// Il micro decide solo se la sfera si e' mossa. Se NON ha commutato (sfera
// bloccata, ma anche micro incastrato sul lato "aperta" o camma slittata), non
// lo si usa piu' per niente: la riapertura e' a tempo, corsa intera, e lo stato
// finale e' Unknown. Con la riapertura ordinaria un micro incastrato chiudeva
// la manovra dopo aux_to_full_open_ms: la valvola restava al ~75 % dichiarata
// Open, e ogni esercizio successivo la chiudeva di un altro quarto.
void ValveActuator::run_exercise()
{
    set_exercise(ValveExercise::Running, false, false);
    set_state(ValveState::Closing);
    cycle_pause();

    // Break-before-make verso CHIUDI, con lo stesso controllo indivisibile di
    // abort_ prima di dare corrente.
    enable_.set(false);
    vTaskDelay(pdMS_TO_TICKS(cfg_.settle_ms));
    dir_.set(false);
    vTaskDelay(pdMS_TO_TICKS(cfg_.settle_ms));
    bool aborted_before_enable = false;
    {
        raii::Lock lock(mutex_);
        aborted_before_enable = abort_;
        if (!aborted_before_enable) enable_.set(true);
    }
    if (aborted_before_enable) {
        ESP_LOGW(TAG, "esercizio annullato prima dell'avvio");
        set_exercise(ValveExercise::Aborted, false, false);
        // La valvola non si e' mossa, ma Open si ridichiara solo se il micro lo
        // conferma ancora: durante la pausa il feedback puo' essere cambiato.
        const ValveSnapshot now = snapshot();
        set_state(now.feedback == ValveFeedback::OpenSide && !now.feedback_fault
                      ? ValveState::Open : ValveState::Unknown);
        return;
    }

    ESP_LOGI(TAG, "esercizio: chiusura parziale");
    const TickType_t started = xTaskGetTickCount();
    bool moved = false;
    bool sensor_fault = false;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
        feed_watchdog();
        if (abort_) break;
        sample_feedback();
        const ValveFeedback feedback = snapshot().feedback;
        // NotOpenSide stabile (gia' filtrato da feedback_settle_ms): la sfera e'
        // scesa sotto l'80 %. Prima di cosi' non si conclude nulla.
        if (feedback == ValveFeedback::NotOpenSide) {
            moved = true;
            break;
        }
        // Coppia incoerente: e' il sensore a essere guasto, non la valvola.
        // Fermarsi subito invece di chiudere alla cieca per tutto il tempo.
        if (feedback_fault(feedback)) {
            sensor_fault = true;
            break;
        }
        // Allo scadere, se il micro sta commutando (Settling) gli si lascia il
        // tempo del filtro: una valvola lenta che passa l'80 % proprio a fine
        // finestra non va dichiarata bloccata.
        const uint32_t elapsed = ticks_to_ms(xTaskGetTickCount() - started);
        if (elapsed >= cfg_.exercise_close_max_ms &&
            (feedback != ValveFeedback::Settling ||
             elapsed >= cfg_.exercise_close_max_ms + cfg_.feedback_settle_ms + kPollMs)) break;
    }
    const uint32_t partial_ms = ticks_to_ms(xTaskGetTickCount() - started);
    drive_idle();
    // Il motore sincrono non si inverte di colpo: la riapertura rispetta la
    // pausa fra manovre come qualunque altra.
    last_manoeuvre_end_ = xTaskGetTickCount();

    if (abort_) {
        // Interrotto da una chiusura forzata o ordinaria, o da stop(): la sfera
        // puo' essere a meta' corsa. Il task raccoglie subito la manovra in attesa.
        ESP_LOGW(TAG, "esercizio interrotto dopo %lu ms", static_cast<unsigned long>(partial_ms));
        set_exercise(ValveExercise::Aborted, false, false);
        set_state(ValveState::Unknown);
        return;
    }

    if (moved) {
        ESP_LOGI(TAG, "esercizio: micro commutato dopo %lu ms, la sfera si muove",
                 static_cast<unsigned long>(partial_ms));
        // L'esito si pubblica prima della riapertura: lo stato Opening che segue
        // genera la callback che lo porta in telemetria.
        set_exercise(ValveExercise::Ok, true, false);
        // Il micro e' affidabile (ha appena commutato): riapertura ordinaria.
        run_manoeuvre(ValveTarget::Open, false, true);
        if (state() != ValveState::Open) {
            // Riapertura interrotta o in timeout: l'esercizio non e' concluso.
            set_exercise(ValveExercise::Aborted, false, false);
        }
    } else {
        if (sensor_fault) {
            ESP_LOGW(TAG, "esercizio: feedback incoerente dopo %lu ms, riapertura a tempo",
                     static_cast<unsigned long>(partial_ms));
            set_exercise(ValveExercise::Aborted, false, false);
        } else {
            ESP_LOGE(TAG, "esercizio: micro fermo dopo %lu ms in chiusura, valvola bloccata?",
                     static_cast<unsigned long>(partial_ms));
            set_exercise(ValveExercise::Seized, true, true);
        }
        run_timed_open();
    }

    // run_exercise -> run_manoeuvre e' un livello piu' profondo di una manovra
    // semplice: si misura anche questo percorso, una volta.
    if (!exercise_stack_reported_) {
        exercise_stack_reported_ = true;
        ESP_LOGI(TAG, "stack libero minimo del task valvola dopo un esercizio: %u byte",
                 static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)));
    }
}

void ValveActuator::cycle_pause()
{
    const uint32_t since_last = ticks_to_ms(xTaskGetTickCount() - last_manoeuvre_end_);
    if (last_manoeuvre_end_ == 0 || since_last >= cfg_.min_cycle_ms) return;
    uint32_t remaining = cfg_.min_cycle_ms - since_last;
    while (remaining > 0 && !abort_) {
        const uint32_t slice = remaining < kPollMs ? remaining : kPollMs;
        vTaskDelay(pdMS_TO_TICKS(slice));
        feed_watchdog();
        remaining -= slice;
    }
}

// Riapertura senza fidarsi del micro: corsa intera piu' margine, poi Unknown.
// I finecorsa interni dell'attuatore tolgono corrente al motore a fine corsa,
// quindi alimentarlo piu' a lungo del necessario e' innocuo.
void ValveActuator::run_timed_open()
{
    set_state(ValveState::Opening);
    cycle_pause();
    if (abort_) {
        set_state(ValveState::Unknown);
        return;
    }
    enable_.set(false);
    vTaskDelay(pdMS_TO_TICKS(cfg_.settle_ms));
    dir_.set(true);
    vTaskDelay(pdMS_TO_TICKS(cfg_.settle_ms));
    bool aborted_before_enable = false;
    {
        raii::Lock lock(mutex_);
        aborted_before_enable = abort_;
        if (!aborted_before_enable) enable_.set(true);
    }
    if (aborted_before_enable) {
        dir_.set(false);
        set_state(ValveState::Unknown);
        return;
    }
    const uint32_t run_ms = cfg_.travel_ms + cfg_.close_margin_ms;
    const TickType_t started = xTaskGetTickCount();
    while (ticks_to_ms(xTaskGetTickCount() - started) < run_ms) {
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
        feed_watchdog();
        if (abort_) break;
        sample_feedback();
    }
    drive_idle();
    last_manoeuvre_end_ = xTaskGetTickCount();
    ESP_LOGW(TAG, "riapertura a tempo terminata: posizione non confermata dal micro");
    set_state(ValveState::Unknown);
}

void ValveActuator::restore_seized()
{
    raii::Lock lock(mutex_);
    seized_ = true;
    exercise_ = ValveExercise::Seized;
}

esp_err_t ValveActuator::exercise()
{
    if (!aux_.present() || !aux_complement_.present()) {
        ESP_LOGW(TAG, "esercizio non disponibile: serve il feedback a due ingressi");
        return ESP_ERR_INVALID_STATE;
    }
    raii::Lock lock(mutex_);
    if (task_ == nullptr || reboot_reserved_ || pending_ || manoeuvre_active_) {
        return ESP_ERR_INVALID_STATE;
    }
    if (state_ != ValveState::Open || feedback_ != ValveFeedback::OpenSide || feedback_fault_) {
        ESP_LOGW(TAG, "esercizio rifiutato: valvola %s, feedback %s",
                 to_string(state_), to_string(feedback_));
        return ESP_ERR_INVALID_STATE;
    }
    pending_ = true;
    pending_force_ = false;
    pending_exercise_ = true;
    pending_target_ = ValveTarget::Open;
    idle_.take(0);
    xTaskNotifyGive(task_);
    return ESP_OK;
}

ValveActuator::Progress ValveActuator::evaluate(ValveTarget target, uint32_t elapsed_ms,
                                                uint32_t& aux_seen_ms, bool forced) const
{
    if (!aux_.present()) {
        // Senza feedback resta solo il tempo di manovra.
        return elapsed_ms >= cfg_.travel_ms ? Progress::Done : Progress::Running;
    }

    // La coppia deve essere stabile e coerente prima di usarla per accorciare
    // una manovra. Entrambi bassi durante l'assestamento RC non sono una conferma.
    const bool aux = snapshot().feedback == ValveFeedback::OpenSide;

    if (target == ValveTarget::Open) {
        if (!aux) {
            aux_seen_ms = kAuxNotSeen; // non conservare una conferma persa
            // Il micro ausiliario NON e' un fine corsa: i fine corsa veri sono
            // interni all'attuatore. Se non si chiude entro il tempo di corsa si
            // degrada al criterio temporale invece di andare in Fault.
            // Con due ingressi completed_state() lascia Unknown se manca conferma.
            //
            // Prima si restava Running fino al timeout e si finiva in Fault
            // permanente. Da li' request() rifiutava ogni comando non forzato, e
            // -- siccome il criterio di conferma OTA richiede valve != Fault --
            // ogni aggiornamento veniva annullato dal rollback dopo 120 s: un
            // filo staccato su un sensore accessorio rendeva il dispositivo non
            // piu' aggiornabile.
            if (elapsed_ms >= cfg_.travel_ms) {
                ESP_LOGW(TAG, "micro ausiliario mai chiuso in %lu ms: apertura "
                              "assunta dal tempo di corsa (sensore o cablaggio?)",
                         static_cast<unsigned long>(elapsed_ms));
                return Progress::Done;
            }
            return Progress::Running;
        }
        if (aux_seen_ms == kAuxNotSeen) {
            aux_seen_ms = elapsed_ms;
            ESP_LOGD(TAG, "micro ausiliario chiuso a %lu ms (80%% di apertura)",
                     static_cast<unsigned long>(elapsed_ms));
        }
        // Il micro chiude all'80%: si lascia finire la corsa.
        return (elapsed_ms - aux_seen_ms) >= cfg_.aux_to_full_open_ms ? Progress::Done
                                                                     : Progress::Running;
    }

    // Chiusura. Il micro che si apre conferma che il motore sta girando; se
    // resta chiuso oltre meta' corsa qualcosa non va (micro incollato, opto in
    // corto, motore bloccato, direzione invertita, rele' guasto).
    //
    // NON si interrompe la corsa per questo, qualunque sia `forced`. Prima la
    // chiusura ordinaria andava in Fault a meta' corsa: con un micro incollato
    // ogni CLOSE da Home Assistant alimentava il motore 5 s e si fermava a meta',
    // reset_fault() riportava a Unknown e il CLOSE successivo ripeteva identico.
    // L'unica chiusura che completava la corsa era quella forzata dall'allarme
    // perdita, che l'utente non puo' innescare: la valvola non era piu'
    // chiudibile a mano, e la direzione negata era proprio quella di sicurezza.
    // L'apertura, nello stesso caso, degrada gia' al criterio temporale.
    //
    // Il micro e' un sensore accessorio: si completa il tempo di corsa (i fine
    // corsa veri sono interni all'attuatore), si segnala una volta sola e si
    // lascia a completed_state() dire Unknown se i contatti non concordano con
    // il target. Il Fault resta riservato al timeout della manovra.
    if (aux && elapsed_ms > cfg_.travel_ms / 2 && aux_seen_ms == kAuxNotSeen) {
        aux_seen_ms = elapsed_ms;  // qui vale "anomalia gia' segnalata"
        ESP_LOGW(TAG, "micro ancora chiuso dopo %lu ms in chiusura%s: la corsa prosegue "
                      "a tempo (sensore, cablaggio o motore?)",
                 static_cast<unsigned long>(elapsed_ms), forced ? " forzata" : "");
    }
    // Una chiusura continua per la corsa intera anche con feedback guasto.
    // L'esito restera' Unknown se i contatti non concordano con il target.
    // L'apertura del micro dice solo "sotto l'80%": la corsa resta temporizzata,
    // con margine (vedi close_margin_ms).
    return elapsed_ms >= cfg_.travel_ms + cfg_.close_margin_ms ? Progress::Done : Progress::Running;
}

esp_err_t ValveActuator::request(ValveTarget target, bool force)
{
    // L'handle va letto E usato sotto il mutex. Prima il controllo era qui fuori
    // e la xTaskNotifyGive() in fondo usava task_ dopo aver rilasciato il lock:
    // fra i due punti il distruttore poteva azzerarlo (xTaskNotifyGive(nullptr)
    // e' un configASSERT, cioe' panic) o, peggio, averlo gia' distrutto,
    // lasciando una notifica su un TCB riciclato.
    TaskHandle_t task = nullptr;

    {
        raii::Lock lock(mutex_);

        if (task_ == nullptr) {
            return ESP_ERR_INVALID_STATE;
        }
        task = task_;

        // La prenotazione del riavvio blocca i comandi ordinari, ma NON una
        // manovra forzata: force significa chiusura di emergenza per perdita, ed
        // e' l'unica azione di sicurezza del dispositivo. Prima usciva di qui
        // prima ancora di guardare `force`, e siccome il percorso di allarme non
        // passa dalla coda comandi era invisibile ai controlli di
        // safe_to_reboot(): l'allarme arrivava, la chiusura veniva rifiutata con
        // ESP_ERR_INVALID_STATE e il dispositivo si riavviava lasciando l'acqua
        // aperta sulla tubazione rotta.
        //
        // Accettarla annulla la prenotazione: chi voleva riavviare dovra'
        // richiedere di nuovo il permesso, e questa volta lo trovera' negato
        // finche' la manovra non e' finita.
        if (reboot_reserved_) {
            if (!force) {
                return ESP_ERR_INVALID_STATE;
            }
            ESP_LOGW(TAG, "manovra forzata: prenotazione di riavvio annullata");
            reboot_reserved_ = false;
        }

        if (state_ == ValveState::Fault && !force && target != ValveTarget::Closed) {
            ESP_LOGW(TAG, "apertura ignorata: attuatore in fault (usare reset_fault)");
            return ESP_ERR_INVALID_STATE;
        }

        // Una richiesta ordinaria non puo' cancellare una manovra di emergenza,
        // ne' accodata ne' IN CORSO. Il secondo caso e' quello che conta: la coda
        // si svuota in microsecondi, mentre la manovra dura una decina di secondi.
        // Senza questo, un "apri" arrivato da Home Assistant durante la chiusura
        // di emergenza veniva accodato e riapriva la valvola due secondi dopo,
        // con l'allarme ancora attivo e nessun evento successivo a richiuderla
        // (LeakGuard resta fermo in Alarm finche' non c'e' acknowledge).
        const bool queued_force = pending_ && pending_force_;
        const bool emergency = queued_force || (manoeuvre_active_ && active_force_);
        if (emergency && !force) {
            const ValveTarget emergency_target = queued_force ? pending_target_ : active_target_;
            if (target != emergency_target) {
                ESP_LOGW(TAG, "comando %s ignorato: manovra forzata verso %s in corso",
                         to_string(target), to_string(emergency_target));
                return ESP_ERR_INVALID_STATE;
            }
            // La richiesta coincide gia' con l'emergenza: non accodare una
            // seconda corsa e non alterarne la precedenza.
            return ESP_OK;
        }

        if (!force) {
            const bool already = (target == ValveTarget::Open && state_ == ValveState::Open) ||
                                 (target == ValveTarget::Closed && state_ == ValveState::Closed);
            if (already && !manoeuvre_active_) {
                // L'ultima destinazione annulla quella ordinaria ancora in
                // coda. Se il worker l'ha acquisita, lo stato puo' essere
                // ancora quello precedente: in tal caso accodare il ritorno.
                pending_ = false;
                pending_force_ = false;
                pending_exercise_ = false;
                idle_.give();
                return ESP_OK;
            }
        }

        pending_force_ = force || (pending_ && pending_force_);
        pending_ = true;
        pending_target_ = target;
        // Un comando vero sostituisce un esercizio ancora in coda.
        pending_exercise_ = false;

        // Una manovra forzata di segno opposto a quella in corso non aspetta che
        // finisca: interromperla libera subito il task, che raccoglie il pending
        // al giro successivo. Con una corsa da decine di secondi, aspettare
        // significava tenere la valvola aperta per tutto quel tempo.
        // Una chiusura, anche ordinaria, interrompe subito un esercizio: e' la
        // direzione sicura e non deve aspettare la riapertura completa.
        if (!force && target == ValveTarget::Closed && manoeuvre_active_ && active_exercise_) {
            ESP_LOGW(TAG, "esercizio interrotto da una richiesta di chiusura");
            abort_ = true;
        }
        if (force && manoeuvre_active_ && active_target_ != target) {
            ESP_LOGW(TAG, "manovra verso %s interrotta da richiesta forzata verso %s",
                     to_string(active_target_), to_string(target));
            abort_ = true;
        }

        // Sotto lo stesso lock di pending_: fuori, fra l'unlock e la take(), uno
        // stop() concorrente poteva consumare il pending e restituire idle_, che
        // questa take() si riprendeva subito lasciando wait_idle() appeso per
        // sempre su una manovra che nessuno avrebbe piu' eseguito.
        idle_.take(0);

        // Notifica sotto lock: vedi il commento in testa alla funzione.
        xTaskNotifyGive(task);
    }

    return ESP_OK;
}

esp_err_t ValveActuator::stop()
{
    bool cancelled_pending = false;
    {
        raii::Lock lock(mutex_);

        // Handle letto e usato sotto lock: stessa ragione di request().
        if (task_ == nullptr) {
            return ESP_ERR_INVALID_STATE;
        }
        cancelled_pending = pending_;
        pending_ = false;
        pending_force_ = false;
        pending_exercise_ = false;
        abort_ = true;
        // Se una manovra e' in corso sara' task_main a restituire idle_ quando
        // finisce; darlo anche qui sbloccherebbe wait_idle() con i rele' ancora
        // eccitati. Se invece non c'e' nulla in esecuzione, la manovra cancellata
        // non arrivera' mai a restituirlo.
        if (cancelled_pending && !manoeuvre_active_) idle_.give();

        if (cancelled_pending) xTaskNotifyGive(task_);
    }

    return ESP_OK;
}

esp_err_t ValveActuator::reset_fault()
{
    ValveStateCallback cb = nullptr;
    void* ctx = nullptr;

    {
        raii::Lock lock(mutex_);
        if (!running_ || task_ == nullptr || pending_ || manoeuvre_active_ || reboot_reserved_) {
            return ESP_ERR_INVALID_STATE;
        }
        if (state_ != ValveState::Fault) {
            return ESP_OK;
        }
        ESP_LOGW(TAG, "fault azzerato: posizione da riacquisire con una manovra");
        state_ = ValveState::Unknown;
        cb = callback_;
        ctx = callback_ctx_;
    }

    if (cb != nullptr) {
        cb(ValveState::Unknown, ctx);
    }
    return ESP_OK;
}

ValveState ValveActuator::state() const
{
    raii::Lock lock(mutex_);
    return state_;
}

ValveSnapshot ValveActuator::snapshot() const
{
    raii::Lock lock(mutex_);
    return {state_, feedback_, feedback_fault_, exercise_, seized_};
}

void ValveActuator::sample_feedback()
{
    if (!aux_.present()) return;

    const bool primary = aux_.active();
    const bool complement = aux_complement_.present() ? aux_complement_.active() : !primary;
    const ValveFeedback raw = primary
        ? (complement ? ValveFeedback::BothActive : ValveFeedback::OpenSide)
        : (complement ? ValveFeedback::NotOpenSide : ValveFeedback::NeitherActive);
    const TickType_t now = xTaskGetTickCount();
    if (raw != feedback_candidate_) {
        feedback_candidate_ = raw;
        feedback_since_ = now;
        set_feedback(ValveFeedback::Settling);
    } else if (ticks_to_ms(now - feedback_since_) >= cfg_.feedback_settle_ms) {
        set_feedback(raw);
    }
}

void ValveActuator::set_feedback(ValveFeedback feedback)
{
    ValveStateCallback cb = nullptr;
    void* ctx = nullptr;
    ValveState current;
    {
        raii::Lock lock(mutex_);
        if (feedback_ == feedback) return;
        feedback_ = feedback;
        // Il recupero richiede la stessa stabilita' del guasto: un impulso su
        // un filo non deve spegnere l'allarme mentre la coppia e' Settling.
        if (feedback != ValveFeedback::Settling)
            feedback_fault_ = feedback_fault(feedback);
        // A riposo un feedback stabile incompatibile invalida la stima. Non
        // trasforma invece il guasto accessorio in un blocco delle chiusure/OTA.
        if (!manoeuvre_active_ &&
            (feedback_fault(feedback) ||
             (state_ == ValveState::Open && feedback == ValveFeedback::NotOpenSide) ||
             (state_ == ValveState::Closed && feedback == ValveFeedback::OpenSide))) {
            if (state_ == ValveState::Open || state_ == ValveState::Closed)
                state_ = ValveState::Unknown;
        }
        current = state_;
        cb = callback_;
        ctx = callback_ctx_;
    }
    if (feedback_fault(feedback)) {
        ESP_LOGW(TAG, "feedback GPIO%d/GPIO%d incoerente: %s",
                 static_cast<int>(cfg_.aux_gpio), static_cast<int>(cfg_.aux_complement_gpio),
                 to_string(feedback));
    }
    if (cb != nullptr) cb(current, ctx);
}

ValveState ValveActuator::completed_state(ValveTarget target) const
{
    // Vale anche con il solo ingresso primario: da quando la chiusura non va piu'
    // in Fault per il micro incollato, un micro ancora attivo a fine corsa deve
    // lasciare Unknown, non dichiarare Closed. Con un ingresso solo il feedback
    // e' OpenSide/NotOpenSide (il complementare e' derivato), e Settling a fine
    // corsa e' anch'esso "non confermato".
    if (aux_.present()) {
        const ValveFeedback expected = target == ValveTarget::Open
            ? ValveFeedback::OpenSide : ValveFeedback::NotOpenSide;
        if (snapshot().feedback != expected) return ValveState::Unknown;
    }
    return target == ValveTarget::Open ? ValveState::Open : ValveState::Closed;
}

bool ValveActuator::is_moving() const
{
    raii::Lock lock(mutex_);
    return state_ == ValveState::Opening || state_ == ValveState::Closing;
}

bool ValveActuator::prepare_reboot()
{
    raii::Lock lock(mutex_);
    if (pending_ || manoeuvre_active_) return false;
    reboot_reserved_ = true;
    // Il task ha gia' completato drive_idle prima di liberare manoeuvre_active_.
    enable_.set(false);
    dir_.set(false);
    return true;
}

void ValveActuator::cancel_reboot()
{
    raii::Lock lock(mutex_);
    reboot_reserved_ = false;
}

esp_err_t ValveActuator::wait_idle(uint32_t timeout_ms) const
{
    const TickType_t ticks = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    const TickType_t started = xTaskGetTickCount();
    TickType_t remaining = ticks;
    while (idle_.take(remaining)) {
        {
            raii::Lock lock(mutex_);
            // Il semaforo e' solo una notifica: fra take() e questo punto un
            // request() puo' aver accodato lavoro. Non ripubblicare un token
            // idle in quel caso, altrimenti i waiter passano col motore acceso.
            if (!pending_ && !manoeuvre_active_) {
                idle_.give();
                return ESP_OK;
            }
        }
        if (timeout_ms != 0) {
            const TickType_t elapsed = xTaskGetTickCount() - started;
            if (elapsed >= ticks) break;
            remaining = ticks - elapsed;
        }
    }
    return ESP_ERR_TIMEOUT;
}

void ValveActuator::set_state_callback(ValveStateCallback cb, void* ctx)
{
    raii::Lock lock(mutex_);
    callback_ = cb;
    callback_ctx_ = ctx;
}

void ValveActuator::set_state(ValveState state)
{
    ValveStateCallback cb = nullptr;
    void* ctx = nullptr;

    {
        raii::Lock lock(mutex_);
        if (state_ == state) {
            return;
        }
        state_ = state;
        cb = callback_;
        ctx = callback_ctx_;
    }

    // Callback fuori dal lock: l'utente potrebbe richiamare state().
    if (cb != nullptr) {
        cb(state, ctx);
    }
}

}  // namespace watercontrol
