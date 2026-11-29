#pragma once

// Logica di protezione perdite: e' il motivo per cui il dispositivo esiste.
//
// Osserva le letture del contatore e riconosce due condizioni anomale:
//
//   1. FLUSSO CONTINUO -- portata sopra soglia ininterrottamente per piu' di
//      continuous_minutes. Tipico di un rubinetto lasciato aperto, di uno
//      sciacquone che perde o di una tubazione rotta.
//
//   2. VOLUME ECCESSIVO -- in una singola erogazione continua viene superato
//      volume_limit_m3. Intercetta le rotture importanti prima che scatti il
//      criterio temporale.
//
// Un'erogazione ("episodio") inizia quando la portata supera flow_threshold e
// finisce quando torna sotto. La soglia serve a ignorare il rumore di misura e
// i micro-consumi; sul Panda PWM-S una portata a zero legge esattamente 0.
//
// Il componente NON comanda direttamente la valvola: emette un allarme tramite
// callback. Chi lo usa decide se chiudere, notificare o entrambi. Questo tiene
// separata la politica dal meccanismo e rende la logica testabile senza
// hardware.

#include <cstdint>

#include "wc_raii.hpp"

namespace watercontrol {

struct MeterReading;  // da meter_panda.hpp

enum class LeakState : uint8_t {
    Disabled,  // sorveglianza disattivata
    Idle,      // nessun flusso in corso
    Flowing,   // erogazione in corso, entro i limiti
    Alarm,     // limite superato, serve acknowledge()
};

enum class LeakReason : uint8_t {
    None,
    ContinuousFlow,  // troppo a lungo
    VolumeLimit,     // troppo volume
    MeterSilent,     // il contatore non risponde piu'
};

const char* to_string(LeakState state);
const char* to_string(LeakReason reason);

struct LeakGuardConfig {
    float flow_threshold_m3h = 0.05f;  // sotto questa portata si considera fermo
    uint32_t continuous_minutes = 60;  // flusso ininterrotto oltre cui e' allarme
    float volume_limit_m3 = 0.5f;      // volume in una erogazione oltre cui e' allarme
    uint32_t meter_silence_s = 300;    // silenzio del contatore oltre cui e' allarme
    bool auto_close = false;           // richiede la chiusura della valvola
    bool enabled = true;

    // Riporta nel dominio valido i campi fuori range, registrando ogni correzione.
    //
    // A differenza di ValveConfig::validate(), che RIFIUTA una configurazione
    // sbagliata, qui si corregge: rifiutare significherebbe non costruire la
    // sorveglianza, cioe' lasciare il dispositivo senza la sua unica funzione di
    // sicurezza proprio perche' un campo del portale conteneva un numero assurdo.
    //
    // I casi che questo chiude, tutti raggiungibili da una POST su /save:
    //   - continuous_minutes enorme: continuous_minutes*60 andava in overflow su
    //     uint32_t. Con 71582789 il prodotto wrappava a 44, cioe' allarme e
    //     chiusura dell'acqua dopo 44 secondi di una qualsiasi erogazione.
    //   - flow_threshold_m3h NaN: ogni confronto con NaN e' falso, quindi nessun
    //     episodio si apriva mai e la protezione era spenta in silenzio, senza
    //     alcun modo di distinguerla dal funzionamento normale.
    //   - flow_threshold_m3h negativo: il confronto era sempre vero, quindi
    //     l'episodio non finiva mai e si arrivava comunque all'allarme.
    void sanitize();
};

// Emessa quando scatta l'allarme. Riceve il motivo e i dati dell'episodio.
struct LeakEvent {
    LeakReason reason = LeakReason::None;
    float episode_volume_m3 = 0.0f;
    uint32_t episode_seconds = 0;
    float flow_m3h = 0.0f;
    bool auto_close_requested = false;

    // Identifica l'allarme che ha generato l'evento. La callback e' invocata
    // fuori dal mutex (necessario: chiude la valvola, che prende un altro lock),
    // quindi fra raise() e l'esecuzione della callback un altro task puo' aver
    // gia' fatto acknowledge(). Senza questo numero la chiusura partiva lo stesso
    // e l'utente vedeva l'acqua chiudersi dopo aver dato l'ok, con il LED verde.
    // Chi agisce sull'evento deve prima chiamare alarm_pending(event.seq).
    uint32_t seq = 0;
};

using LeakCallback = void (*)(const LeakEvent& event, void* ctx);

// Fotografia coerente dello stato, presa sotto un unico lock. Gli accessori
// singoli restano per gli usi puntuali, ma chi deve pubblicare l'intero stato
// (telemetria MQTT) deve usare questa: fra una state() e la reason() successiva
// il task del contatore puo' aver fatto scattare o chiuso un episodio, e la
// combinazione che ne usciva non era mai esistita davvero.
struct LeakSnapshot {
    LeakState state = LeakState::Idle;
    LeakReason reason = LeakReason::None;
    float episode_volume_m3 = 0.0f;
    uint32_t episode_seconds = 0;
    bool enabled = false;
    bool auto_close = false;
};

class LeakGuard {
public:
    explicit LeakGuard(const LeakGuardConfig& config);
    ~LeakGuard() = default;

    // Da verificare subito dopo la costruzione. LeakGuard e' l'unico componente
    // costruito direttamente invece che con create(): senza questo controllo, un
    // mutex non allocato (heap esaurito al boot) porterebbe ogni raii::Lock a
    // fare xSemaphoreTake(nullptr), cioe' un assert dentro la protezione perdite.
    bool valid() const { return mutex_.valid(); }

    LeakGuard(const LeakGuard&) = delete;
    LeakGuard& operator=(const LeakGuard&) = delete;

    // Va chiamata a ogni lettura del contatore, tipicamente dal callback di
    // PandaMeter. Puo' invocare la callback di allarme: non e' rientrante.
    void update(const MeterReading& reading);

    // Va chiamata periodicamente (anche senza letture) per far scattare il
    // criterio MeterSilent. now_us da esp_timer_get_time().
    void tick(int64_t now_us);

    // Azzera l'allarme e chiude l'episodio in corso. Finche' non viene chiamata
    // lo stato resta Alarm; MeterSilent puo' escalare a un allarme di perdita
    // quando tornano letture valide, anche senza acknowledge intermedio.
    void acknowledge();

    void set_enabled(bool enabled);
    // Applies only to alarms raised afterwards: enabling it while an alarm is
    // already latched does not move the valve, the user closes it explicitly.
    // Unlike set_config(), the current episode keeps accumulating.
    void set_auto_close(bool auto_close);
    void set_config(const LeakGuardConfig& config);
    LeakGuardConfig config() const;

    LeakState state() const;
    LeakReason reason() const;
    float episode_volume_m3() const;
    uint32_t episode_seconds() const;
    LeakSnapshot snapshot() const;

    void set_callback(LeakCallback cb, void* ctx);

    // true se l'allarme identificato da seq e' ancora quello in corso. Va
    // interrogata dalla callback prima di agire: vedi LeakEvent::seq.
    bool alarm_pending(uint32_t seq) const;

    // true finche' un allarme non e' stato riconosciuto, ANCHE se nel frattempo
    // la sorveglianza e' stata disattivata. Serve a impedire che un
    // "disattiva protezione" faccia da acknowledge implicito.
    bool alarm_latched() const;

    // Ripristina all'avvio un allarme di perdita (ContinuousFlow o VolumeLimit)
    // rimasto agganciato prima di un reset. Senza, un black-out, un brownout o
    // un panic dopo l'allarme lo cancellavano: interblocco OPEN sparito,
    // leak/alarm=OFF in Home Assistant e, con valve_open_on_boot, valvola
    // riaperta sulla tubazione rotta. Non emette la callback: chi ripristina
    // decide se chiudere. Altri motivi vengono ignorati (MeterSilent si
    // ripresenta da solo se il contatore e' ancora muto).
    void restore_alarm(LeakReason reason);

private:
    void raise(LeakReason reason, float flow);  // chiamare con il mutex preso
    void end_episode();                         // chiamare con il mutex preso
    void log_alarm(const LeakEvent& event) const;  // chiamare SENZA il mutex

    mutable raii::Mutex mutex_{};

    LeakGuardConfig cfg_{};
    LeakState state_ = LeakState::Idle;
    LeakReason reason_ = LeakReason::None;

    bool episode_active_ = false;
    int64_t episode_start_us_ = 0;
    float episode_start_total_ = 0.0f;
    float episode_volume_ = 0.0f;
    uint32_t episode_seconds_ = 0;

    int64_t last_reading_us_ = 0;
    bool seen_reading_ = false;

    // Istante del primo tick(), usato come riferimento del silenzio finche' il
    // contatore non ha mai risposto. Prima si usciva subito quando seen_reading_
    // era falso, rimandando "all'avvio" un allarme che in app_main non esisteva:
    // con il cavo RS485 staccato o l'indirizzo Modbus sbagliato il dispositivo
    // restava per sempre in idle, dichiarando una sorveglianza che non c'era.
    int64_t first_tick_us_ = 0;
    bool seen_tick_ = false;

    // Cambia a ogni nuovo allarme. Vedi LeakEvent::seq.
    uint32_t alarm_seq_ = 0;

    LeakCallback callback_ = nullptr;
    void* callback_ctx_ = nullptr;
};

}  // namespace watercontrol
