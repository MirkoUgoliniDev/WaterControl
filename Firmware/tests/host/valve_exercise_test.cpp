// Ciclo di esercizio anti-grippaggio della valvola: chiusura parziale fino alla
// commutazione del micro ausiliario (80 % di apertura), poi riapertura.
//
// Ogni scenario parte da una valvola nuova e passa dal task reale (task_main):
// nessuno stato interno e' impostato a mano dal test, a parte la posizione
// iniziale Open confermata dal micro.
#include "fake.hpp"
#include <cassert>
#define private public
#include "../../components/valve_3point/valve_3point.hpp"
#undef private
#include "../../components/valve_3point/valve_3point.cpp"

using namespace watercontrol;
using watercontrol::raii::fake_gpio_levels;

namespace {

// Modello fisico: la sfera si muove di `speed` % al ms solo con K2 eccitato;
// K1 attivo = apertura. Il micro e' sul lato "aperta" sopra l'80 %.
struct Ball {
    double position = 100.0;
    double lowest = 100.0;
    double speed = 0.01;          // 10 %/s: corsa intera in 10 s
    bool seized = false;          // la sfera non si muove
    bool stuck_micro = false;     // micro incastrato sul lato "aperta"
    TickType_t fault_at = 0;      // da qui coppia incoerente (BothActive)
    TickType_t last = 0;
    TickType_t close_energised_ms = 0;   // ms totali con motore in chiusura
    TickType_t open_energised_ms = 0;    // ms totali con motore in apertura
};
Ball ball;
ValveActuator* current = nullptr;
std::function<void()> event;     // azione del test a un certo istante

void apply_levels()
{
    if (ball.fault_at != 0 && fake_ticks >= ball.fault_at) {
        fake_gpio_levels[7] = 0; fake_gpio_levels[8] = 0;   // entrambi attivi
        return;
    }
    const bool open_side = ball.stuck_micro || ball.position >= 80.0;
    // Optoisolatori attivi bassi: OpenSide = GPIO7 basso, GPIO8 alto.
    fake_gpio_levels[7] = open_side ? 0 : 1;
    fake_gpio_levels[8] = open_side ? 1 : 0;
}

void physics()
{
    const TickType_t dt = fake_ticks - ball.last;
    ball.last = fake_ticks;
    if (current && current->enable_.active) {
        if (current->dir_.active) ball.open_energised_ms += dt; else ball.close_energised_ms += dt;
        if (!ball.seized) {
            ball.position += (current->dir_.active ? 1.0 : -1.0) * static_cast<double>(dt) * ball.speed;
            if (ball.position > 100.0) ball.position = 100.0;
            if (ball.position < 0.0) ball.position = 0.0;
        }
    }
    if (ball.position < ball.lowest) ball.lowest = ball.position;
    apply_levels();
    if (event) event();
}

ValveConfig config()
{
    ValveConfig c;
    c.dir_gpio = 5;
    c.enable_gpio = 6;
    c.aux_gpio = 7;
    c.aux_complement_gpio = 8;
    return c;
}

// Valvola nuova, aperta e confermata dal micro.
std::unique_ptr<ValveActuator> fresh_open(Ball b = Ball{})
{
    ball = b;
    ball.last = fake_ticks;
    event = {};
    apply_levels();
    auto valve = ValveActuator::create(config());
    assert(valve);
    current = valve.get();
    fake_ticks += valve->cfg_.feedback_settle_ms;
    valve->sample_feedback();
    assert(valve->snapshot().feedback == ValveFeedback::OpenSide);
    valve->set_state(ValveState::Open);
    return valve;
}

// Esegue il task finche' non resta piu' lavoro (coda vuota, nessuna manovra).
void run_task(ValveActuator& valve)
{
    int idle = 0;
    fake_delay = physics;
    fake_wait = [&] {
        fake_ticks += 20;
        physics();
        idle = (!valve.pending_ && !valve.manoeuvre_active_) ? idle + 1 : 0;
        if (idle >= 3) valve.running_ = false;
    };
    valve.running_ = true;
    valve.task_main();
    fake_wait = {};
    fake_delay = {};
    event = {};
}

}  // namespace

int main()
{
    // --- configurazione: confini esatti ---
    {
        auto c = config();
        assert(c.validate() == ESP_OK);
        c.exercise_close_max_ms = c.feedback_settle_ms + 19; assert(c.validate() == ESP_ERR_INVALID_ARG);
        c.exercise_close_max_ms = c.feedback_settle_ms + 20; assert(c.validate() == ESP_OK);
        c.exercise_close_max_ms = c.travel_ms;               assert(c.validate() == ESP_ERR_INVALID_ARG);
        c.exercise_close_max_ms = c.travel_ms - 1;           assert(c.validate() == ESP_OK);
    }

    // --- rifiuti: solo da Open confermata, ferma, senza riavvio prenotato ---
    {
        auto valve = fresh_open();
        valve->set_state(ValveState::Unknown);
        assert(valve->exercise() == ESP_ERR_INVALID_STATE);
        valve->set_state(ValveState::Closed);
        assert(valve->exercise() == ESP_ERR_INVALID_STATE);
        valve->set_state(ValveState::Fault);
        assert(valve->exercise() == ESP_ERR_INVALID_STATE);
        valve->set_state(ValveState::Open);
        assert(valve->prepare_reboot());
        assert(valve->exercise() == ESP_ERR_INVALID_STATE);
        valve->cancel_reboot();
        // Feedback sul lato sbagliato con stato Open (stato non ancora
        // invalidato perche' una manovra e' attiva): rifiutato dal feedback.
        valve->manoeuvre_active_ = true;
        fake_gpio_levels[7] = 1; fake_gpio_levels[8] = 0;
        valve->sample_feedback(); fake_ticks += 400; valve->sample_feedback();
        valve->manoeuvre_active_ = false;
        assert(valve->state() == ValveState::Open);
        assert(valve->exercise() == ESP_ERR_INVALID_STATE);
        // Senza secondo ingresso l'esercizio non e' disponibile.
        auto single = config(); single.aux_complement_gpio = GPIO_NUM_NC;
        auto one = ValveActuator::create(single);
        assert(one && one->exercise() == ESP_ERR_INVALID_STATE);
    }

    // --- esercizio riuscito, dal task ---
    {
        auto valve = fresh_open();
        assert(valve->exercise() == ESP_OK);
        assert(valve->prepare_reboot() == false);           // lavoro in coda
        run_task(*valve);
        assert(valve->snapshot().exercise == ValveExercise::Ok);
        assert(!valve->snapshot().seized);
        assert(valve->state() == ValveState::Open);
        assert(ball.lowest < 80.0 && ball.lowest > 70.0);    // si ferma appena il micro commuta
        assert(ball.position > 99.0);
        // Chiusura parziale: ~2 s per scendere sotto l'80 % + filtro 400 ms.
        assert(ball.close_energised_ms >= 2000 && ball.close_energised_ms <= 2600);
        assert(!valve->enable_.active && !valve->dir_.active);
    }

    // --- sfera bloccata: Seized, riapertura a tempo, stato Unknown ---
    {
        Ball b; b.seized = true;
        auto valve = fresh_open(b);
        assert(valve->exercise() == ESP_OK);
        run_task(*valve);
        assert(valve->snapshot().exercise == ValveExercise::Seized && valve->snapshot().seized);
        assert(valve->state() == ValveState::Unknown);
        // Chiusura al massimo per la finestra (+ un poll); riapertura per la
        // corsa intera piu' margine, senza fidarsi del micro.
        assert(ball.close_energised_ms >= valve->cfg_.exercise_close_max_ms &&
               ball.close_energised_ms <= valve->cfg_.exercise_close_max_ms + 40);
        assert(ball.open_energised_ms >= valve->cfg_.travel_ms + valve->cfg_.close_margin_ms);
        // Una manovra che non cambia lato del micro non azzera la segnalazione.
        valve->set_state(ValveState::Open);
        valve->run_manoeuvre(ValveTarget::Open, true);
        assert(valve->snapshot().seized);
    }

    // --- micro incastrato sul lato "aperta" (la sfera invece si muove) ---
    // Regressione: la riapertura ordinaria si fermava dopo 2,5 s e lasciava la
    // valvola al ~75 % dichiarata Open; ripetuto, chiudeva l'acqua di casa.
    {
        Ball b; b.stuck_micro = true;
        auto valve = fresh_open(b);
        for (int cycle = 0; cycle < 4; ++cycle) {
            valve->set_state(ValveState::Open);
            valve->seized_ = false;  // esercizio manuale ripetuto dopo un controllo
            assert(valve->exercise() == ESP_OK);
            run_task(*valve);
            assert(valve->snapshot().seized);
            assert(valve->state() == ValveState::Unknown);   // mai Open non confermata
            assert(ball.position > 99.0);                     // sempre tutta riaperta
        }
    }

    // --- feedback guasto durante la chiusura parziale: non e' "bloccata" ---
    {
        Ball b; b.fault_at = fake_ticks + 500;
        auto valve = fresh_open(b);
        ball.fault_at = fake_ticks + 500;
        assert(valve->exercise() == ESP_OK);
        run_task(*valve);
        assert(valve->snapshot().exercise == ValveExercise::Aborted);
        assert(!valve->snapshot().seized);
        assert(valve->state() == ValveState::Unknown);
        assert(ball.close_energised_ms < 1200);              // nessuna chiusura alla cieca
        assert(ball.position > 99.0);                         // riapertura a tempo
    }

    // --- valvola lenta: il micro commuta allo scadere della finestra ---
    {
        Ball b; b.speed = 0.0042;   // sotto l'80 % dopo ~4,8 s
        auto valve = fresh_open(b);
        assert(valve->exercise() == ESP_OK);
        run_task(*valve);
        assert(valve->snapshot().exercise == ValveExercise::Ok && !valve->snapshot().seized);
        assert(valve->state() == ValveState::Open);
    }

    // --- chiusura forzata (allarme perdita) in ogni fase dell'esercizio ---
    // Fasi: pausa fra manovre, chiusura parziale, riapertura. In ogni caso
    // la chiusura parte entro ~150 ms e la valvola finisce Closed.
    for (int phase = 0; phase < 3; ++phase) {
        auto valve = fresh_open();
        if (phase == 0) valve->last_manoeuvre_end_ = fake_ticks;  // pausa da 2 s attiva
        assert(valve->exercise() == ESP_OK);
        TickType_t requested_at = 0;
        TickType_t close_started = 0;
        const TickType_t trigger = fake_ticks + (phase == 0 ? 500 : phase == 1 ? 1000 : 5500);
        event = [&] {
            if (!requested_at && fake_ticks >= trigger) {
                requested_at = fake_ticks;
                assert(valve->request(ValveTarget::Closed, true) == ESP_OK);
            }
            if (requested_at && !close_started && valve->enable_.active && !valve->dir_.active)
                close_started = fake_ticks;
        };
        run_task(*valve);
        assert(requested_at && close_started);
        assert(close_started - requested_at <= 150);
        assert(valve->snapshot().exercise == ValveExercise::Aborted);
        assert(valve->state() == ValveState::Closed);
        assert(ball.position < 1.0);
        if (phase == 0) assert(ball.open_energised_ms == 0);  // mai aperta prima
    }

    // --- chiusura ORDINARIA durante l'esercizio: interrompe, non riapre ---
    {
        auto valve = fresh_open();
        assert(valve->exercise() == ESP_OK);
        bool requested = false;
        double position_at_request = 0;
        const TickType_t trigger = fake_ticks + 1000;
        event = [&] {
            if (!requested && fake_ticks >= trigger) {
                requested = true;
                position_at_request = ball.position;
                assert(valve->request(ValveTarget::Closed) == ESP_OK);
            }
            if (requested) assert(ball.position <= position_at_request + 0.5);  // mai riaperta
        };
        run_task(*valve);
        assert(valve->snapshot().exercise == ValveExercise::Aborted);
        assert(valve->state() == ValveState::Closed);
    }

    // --- apertura ordinaria durante l'esercizio: accodata e poi scartata ---
    {
        auto valve = fresh_open();
        assert(valve->exercise() == ESP_OK);
        bool requested = false;
        const TickType_t trigger = fake_ticks + 1000;
        event = [&] {
            if (!requested && fake_ticks >= trigger) {
                requested = true;
                assert(valve->request(ValveTarget::Open) == ESP_OK);
            }
        };
        run_task(*valve);
        assert(valve->snapshot().exercise == ValveExercise::Ok);
        assert(valve->state() == ValveState::Open && ball.position > 99.0);
    }

    // --- stop() durante la riapertura: Aborted, posizione ignota ---
    {
        auto valve = fresh_open();
        assert(valve->exercise() == ESP_OK);
        bool stopped = false;
        event = [&] {
            if (!stopped && valve->dir_.active && valve->enable_.active) {
                stopped = true;
                assert(valve->stop() == ESP_OK);
            }
        };
        run_task(*valve);
        assert(stopped);
        assert(valve->snapshot().exercise == ValveExercise::Aborted);
        assert(valve->state() == ValveState::Unknown);
        assert(!valve->enable_.active);
    }

    // --- un comando o uno stop sostituiscono un esercizio ancora in coda ---
    {
        auto valve = fresh_open();
        assert(valve->exercise() == ESP_OK);
        assert(valve->exercise() == ESP_ERR_INVALID_STATE);  // gia' in coda
        assert(valve->request(ValveTarget::Closed) == ESP_OK);
        assert(valve->pending_ && !valve->pending_exercise_);
        assert(valve->stop() == ESP_OK);
        assert(!valve->pending_ && !valve->pending_exercise_);

        auto other = fresh_open();
        assert(other->exercise() == ESP_OK);
        assert(other->request(ValveTarget::Open) == ESP_OK);  // gia' aperta: annulla la coda
        assert(!other->pending_ && !other->pending_exercise_);
        run_task(*other);
        assert(other->snapshot().exercise == ValveExercise::Never);
        assert(ball.close_energised_ms == 0);
    }

    // --- segnalazione ripristinata dopo un riavvio, azzerata da un esercizio ok ---
    {
        auto valve = fresh_open();
        valve->restore_seized();
        assert(valve->snapshot().seized && valve->snapshot().exercise == ValveExercise::Seized);
        assert(valve->exercise() == ESP_OK);
        run_task(*valve);
        assert(valve->snapshot().exercise == ValveExercise::Ok && !valve->snapshot().seized);
    }

    current = nullptr;
    puts("Valve exercise: boundaries, rejections, ok/seized/stuck micro/sensor fault/slow valve, "
         "forced and ordinary close in every phase, stop, queueing and restore passed");
}
