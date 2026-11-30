#pragma once

// Controllo di una valvola motorizzata con comando a 3 punti (3 contatti),
// tipo Caleffi serie 644 (es. 644248: 1/2", 24 V~, 8 VA, manovra 10 s).
//
// TOPOLOGIA RELÈ ATTESA -- interlock strutturale
// ----------------------------------------------
// L'attuatore a 3 punti ha un comune e due ingressi (APRI / CHIUDI) che non
// devono MAI essere alimentati insieme. Invece di due relè indipendenti con
// interlock a contatti incrociati, questo componente assume:
//
//   K1 (SPDT) = selettore direzione   -> dir_gpio
//   K2 (SPST) = enable alimentazione  -> enable_gpio
//
//   24V~L --[K2 NO]--+-- COM di K1
//                    |
//               K1:  NC --> filo CHIUDI
//                    NO --> filo APRI
//   24V~N ------------------> filo COMUNE
//
// APRI e CHIUDI sono i due poli dello stesso deviatore: è fisicamente
// impossibile alimentarli insieme, indipendentemente da bug software, glitch dei
// GPIO al boot o brown-out. In più K1 commuta sempre a vuoto (con K2 aperto),
// quindi non forma arco e i contatti durano.
//
// MICROINTERRUTTORE AUSILIARIO
// ----------------------------
// Sulla serie 644 il micro ausiliario NON è un fine corsa: chiude a un valore
// medio di apertura dell'80 %. Quindi:
//   - in apertura  -> la chiusura del micro è evidenza positiva di movimento;
//                     la corsa si completa dopo aux_to_full_open_ms
//   - in chiusura  -> l'apertura del micro dice solo "sotto l'80 %"; la chiusura
//                     completa è determinata dal tempo di manovra
// I fine corsa veri sono interni all'attuatore e tolgono corrente al motore.

#include <atomic>
#include <cstdint>
#include <memory>

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "wc_raii.hpp"

namespace watercontrol {

enum class ValveState : uint8_t {
    Unknown,  // posizione ignota (al boot, senza feedback dal micro ausiliario)
    Closed,
    Open,
    Opening,
    Closing,
    Fault,    // timeout di manovra: serve reset_fault() (il feedback non porta mai qui)
};

enum class ValveTarget : uint8_t {
    Closed,
    Open,
};

// Stati elettrici filtrati del micro in scambio, non finecorsa meccanici.
enum class ValveFeedback : uint8_t {
    Unavailable,
    Settling,
    OpenSide,       // GPIO7 attivo, GPIO8 inattivo
    NotOpenSide,    // GPIO7 inattivo, GPIO8 attivo: NON prova di chiusura completa
    BothActive,
    NeitherActive,
};

constexpr bool feedback_fault(ValveFeedback feedback)
{
    return feedback == ValveFeedback::BothActive || feedback == ValveFeedback::NeitherActive;
}

// Esito dell'ultimo ciclo di esercizio (chiusura parziale e riapertura).
enum class ValveExercise : uint8_t {
    Never,    // nessun esercizio dall'avvio
    Running,  // in corso
    Ok,       // il micro ha commutato: la sfera si muove
    Seized,   // il micro non ha commutato: valvola probabilmente bloccata
    Aborted,  // interrotto (chiusura di emergenza, stop, timeout)
};

struct ValveSnapshot {
    ValveState state;
    ValveFeedback feedback;
    bool feedback_fault = false; // resta attivo durante l'assestamento del recupero
    ValveExercise exercise = ValveExercise::Never;
    // Vero dopo un esercizio senza movimento. Si azzera con un esercizio riuscito
    // o con una manovra completa che fa commutare il micro.
    bool seized = false;
};

const char* to_string(ValveState state);
const char* to_string(ValveTarget target);
const char* to_string(ValveFeedback feedback);
const char* to_string(ValveExercise exercise);

struct ValveConfig {
    // --- pin ---
    gpio_num_t dir_gpio = GPIO_NUM_NC;     // K1 SPDT: attivo = APRI, riposo = CHIUDI
    gpio_num_t enable_gpio = GPIO_NUM_NC;  // K2 SPST: attivo = motore alimentato
    gpio_num_t aux_gpio = GPIO_NUM_NC;     // micro ausiliario (GPIO_NUM_NC se non cablato)
    gpio_num_t aux_complement_gpio = GPIO_NUM_NC; // secondo opto, GPIO8 sulla N16R8-U

    bool relay_active_high = true;  // GPIO alto = LED del PC817 acceso = ULN2003 in conduzione = bobina eccitata
    bool aux_active_high = false;   // false: optoisolatore che tira il pin a massa

    // --- tempi (default per Caleffi 644248, manovra 10 s) ---
    uint32_t travel_ms = 10000;             // corsa nominale 0->90 gradi
    uint32_t timeout_ms = 15000;            // oltre questo la manovra va in Fault
    // Tempo extra di alimentazione in chiusura. Il datasheet Caleffi da' 10 s a
    // "50-60 Hz": un motore sincrono a 50 Hz puo' impiegarne ~12. Fermarsi a
    // travel_ms lasciava la sfera qualche grado prima del finecorsa, e un CLOSE
    // successivo era scartato come "gia' chiusa". In eccesso e' innocuo: i
    // finecorsa interni tolgono gia' corrente al motore.
    uint32_t close_margin_ms = 3000;
    uint32_t aux_to_full_open_ms = 2500;    // dal micro (80 %) alla corsa completa
    uint32_t settle_ms = 20;                // assestamento contatti fra K2 e K1
    uint32_t min_cycle_ms = 2000;           // pausa minima fra due manovre
    uint32_t feedback_settle_ms = 400;      // stabilita' coppia: filtro RC e commutazione
    // Esercizio: durata massima della chiusura parziale. Da tutta aperta il micro
    // commuta sotto l'80 % dopo circa aux_to_full_open_ms, piu' feedback_settle_ms
    // di filtro; 5 s lasciano la sfera intorno a meta' corsa nel caso peggiore,
    // senza mai chiudere l'acqua.
    uint32_t exercise_close_max_ms = 5000;

    // --- task ---
    // 4096: la catena manovra -> set_state -> callback applicativa (snapshot di
    // valvola e LeakGuard, LED, log con tre %s) non era misurata al picco; con
    // 3072 il margine stimato era sotto 1 KB. Il task logga il minimo di stack
    // libero dopo la prima manovra: ridimensionare su quel dato.
    uint32_t task_stack = 4096;
    UBaseType_t task_priority = 5;
    BaseType_t task_core = tskNO_AFFINITY;

    esp_err_t validate() const;
};

// Callback invocata a ogni cambio di stato o feedback. Gira nel contesto del task della
// valvola: non bloccare, non fare I/O lento. Tipicamente serve a pubblicare su
// MQTT tramite una coda.
using ValveStateCallback = void (*)(ValveState state, void* ctx);

class ValveActuator {
public:
    // Unico punto di costruzione. Ritorna nullptr (e logga) se la configurazione
    // non è valida o se una risorsa non è disponibile.
    static std::unique_ptr<ValveActuator> create(const ValveConfig& config);

    ~ValveActuator();

    ValveActuator(const ValveActuator&) = delete;
    ValveActuator& operator=(const ValveActuator&) = delete;
    ValveActuator(ValveActuator&&) = delete;
    ValveActuator& operator=(ValveActuator&&) = delete;

    // Comandi non bloccanti: accodano la manovra e ritornano subito.
    // force = true ripete la manovra anche se lo stato corrente è già il target
    // (utile per una chiusura di emergenza: non ci si fida dello stato stimato).
    esp_err_t request(ValveTarget target, bool force = false);
    esp_err_t open(bool force = false) { return request(ValveTarget::Open, force); }
    esp_err_t close(bool force = false) { return request(ValveTarget::Closed, force); }

    // Ciclo di esercizio anti-grippaggio: chiusura parziale finche' il micro
    // ausiliario commuta (sotto l'80 %), poi riapertura completa. Non bloccante.
    // Accettato solo a valvola Open, ferma, con feedback a due ingressi sano e
    // OpenSide; altrimenti ESP_ERR_INVALID_STATE (anche senza
    // micro: serve il feedback a due ingressi). Non e' mai forzato: qualunque
    // richiesta di chiusura (forzata o ordinaria) lo interrompe subito.
    esp_err_t exercise();
    // Ripristina all'avvio la segnalazione di valvola bloccata salvata in NVS.
    void restore_seized();

    // Interrompe la manovra in corso: toglie l'enable e lascia la valvola dove
    // si trova (l'attuatore non ha ritorno a molla). Lo stato diventa Unknown.
    esp_err_t stop();

    // Esce da Fault. Lo stato torna Unknown: la posizione va riacquisita con una
    // manovra di riferimento.
    // Rifiutato durante lavoro accodato/in corso, riavvio prenotato o arresto.
    esp_err_t reset_fault();

    ValveState state() const;
    ValveSnapshot snapshot() const;
    bool is_moving() const;
    // Prenota il riavvio solo dopo aver completato anche il lavoro accodato.
    // Da quel momento nuovi comandi sono rifiutati fino a reset/cancel_reboot.
    bool prepare_reboot();
    void cancel_reboot();
    bool aux_active() const { return aux_.active(); }  // lettura diretta del micro

    // Attende la fine della manovra in corso. timeout_ms == 0 -> attesa infinita.
    esp_err_t wait_idle(uint32_t timeout_ms) const;

    void set_state_callback(ValveStateCallback cb, void* ctx);

private:
    ValveActuator() = default;

    esp_err_t init(const ValveConfig& config);

    static void task_trampoline(void* arg);
    void task_main();

    // forced = manovra di emergenza: salta la pausa fra cicli.
    // after_exercise: la valvola e' a meta' corsa, uno stop prima dell'avvio
    // lascia Unknown invece dello stato precedente.
    void run_manoeuvre(ValveTarget target, bool forced, bool after_exercise = false);
    // Chiusura parziale + riapertura; chiamata solo dal task della valvola.
    void run_exercise();
    // Riapertura a corsa intera senza usare il micro; lascia lo stato Unknown.
    void run_timed_open();
    // Pausa minima fra manovre, a fette, interrotta da abort_.
    void cycle_pause();
    void set_exercise(ValveExercise result, bool seized_known, bool seized);
    void drive_idle();  // sgancia enable e riporta il selettore a riposo
    void feed_watchdog();  // reset del TWDT, solo se il task e' iscritto

    void set_state(ValveState state);
    void sample_feedback();
    void set_feedback(ValveFeedback feedback);
    ValveState completed_state(ValveTarget target) const;

    enum class Progress : uint8_t { Running, Done, Fault };
    // Valuta l'avanzamento della manovra in base a tempo e micro ausiliario.
    // aux_seen_ms tiene traccia dell'istante in cui il micro ha chiuso.
    Progress evaluate(ValveTarget target, uint32_t elapsed_ms, uint32_t& aux_seen_ms,
                      bool forced = false) const;

    ValveConfig cfg_{};

    raii::GpioOut enable_{};
    raii::GpioOut dir_{};
    raii::GpioIn aux_{};
    raii::GpioIn aux_complement_{};

    // Candidato aggiornato solo dal task della valvola (o init prima del task).
    ValveFeedback feedback_candidate_ = ValveFeedback::Unavailable;
    TickType_t feedback_since_ = 0;

    raii::Mutex mutex_{};
    raii::BinarySemaphore idle_{};
    raii::BinarySemaphore task_exited_{};

    TaskHandle_t task_ = nullptr;
    // Letti e scritti da task diversi senza mutex: volatile non ordina nulla e
    // non garantisce l'atomicita' della scrittura.
    std::atomic<bool> running_{false};
    std::atomic<bool> abort_{false};

    ValveState state_ = ValveState::Unknown;
    ValveFeedback feedback_ = ValveFeedback::Unavailable; // protetto da mutex_
    bool feedback_fault_ = false;
    bool pending_ = false;
    // true se la manovra accodata e' di emergenza: nessun comando ordinario puo'
    // sostituirla con una di segno opposto.
    bool pending_force_ = false;
    bool manoeuvre_active_ = false;
    bool reboot_reserved_ = false;
    ValveTarget pending_target_ = ValveTarget::Closed;
    // La manovra accodata e' un esercizio (pending_target_ = Open). Qualunque
    // request() o stop() lo sostituisce.
    bool pending_exercise_ = false;
    ValveExercise exercise_ = ValveExercise::Never;  // protetto da mutex_
    bool seized_ = false;                            // protetto da mutex_
    // Direzione della manovra in corso, per decidere se una richiesta forzata
    // deve interromperla o puo' lasciarla finire.
    ValveTarget active_target_ = ValveTarget::Closed;
    // Vero se la manovra IN CORSO e' di emergenza. pending_force_ copre solo la
    // finestra fra l'accodamento e la presa in carico, che dura microsecondi; la
    // manovra vera dura una decina di secondi ed e' quella da proteggere.
    bool active_force_ = false;
    // Vero se la manovra in corso e' un esercizio: una chiusura ordinaria lo
    // interrompe (request()).
    bool active_exercise_ = false;
    bool exercise_stack_reported_ = false;  // solo task della valvola
    TickType_t last_manoeuvre_end_ = 0;
    // Usati solo dal task della valvola.
    bool watchdog_subscribed_ = false;
    bool stack_reported_ = false;

    ValveStateCallback callback_ = nullptr;
    void* callback_ctx_ = nullptr;
};

}  // namespace watercontrol
