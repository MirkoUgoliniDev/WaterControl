// Ciclo di esercizio anti-grippaggio della valvola: chiusura parziale fino alla
// commutazione del micro ausiliario (80 % di apertura), poi riapertura completa.
#include "fake.hpp"
#include <cassert>
#define private public
#include "../../components/valve_3point/valve_3point.hpp"
#undef private
#include "../../components/valve_3point/valve_3point.cpp"

using namespace watercontrol;
using watercontrol::raii::fake_gpio_levels;

namespace {

// Modello fisico minimo: la sfera si muove di 10 % al secondo (corsa 10 s) solo
// con K2 eccitato; K1 attivo = apertura. Il micro e' sul lato "aperta" sopra
// l'80 %. seized = la sfera non si muove.
struct Ball {
    double position = 100.0;
    double lowest = 100.0;
    bool seized = false;
    TickType_t last = 0;
};
Ball ball;
ValveActuator* current = nullptr;

void levels_for(double position)
{
    const bool open_side = position >= 80.0;
    // Optoisolatori attivi bassi: OpenSide = GPIO7 basso, GPIO8 alto.
    fake_gpio_levels[7] = open_side ? 0 : 1;
    fake_gpio_levels[8] = open_side ? 1 : 0;
}

void physics()
{
    const double dt = static_cast<double>(fake_ticks - ball.last);
    ball.last = fake_ticks;
    if (current && current->enable_.active && !ball.seized) {
        ball.position += (current->dir_.active ? 1.0 : -1.0) * dt * 0.01;
        if (ball.position > 100.0) ball.position = 100.0;
        if (ball.position < 0.0) ball.position = 0.0;
    }
    if (ball.position < ball.lowest) ball.lowest = ball.position;
    levels_for(ball.position);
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

// Valvola aperta e confermata dal micro, ferma da oltre la pausa fra cicli.
void reset_open(ValveActuator& valve, bool seized)
{
    ball = Ball{};
    ball.seized = seized;
    ball.last = fake_ticks;
    levels_for(100.0);
    valve.sample_feedback();
    fake_ticks += valve.cfg_.feedback_settle_ms;
    valve.sample_feedback();
    valve.set_state(ValveState::Open);
    valve.last_manoeuvre_end_ = 0;
    assert(valve.snapshot().feedback == ValveFeedback::OpenSide);
}

}  // namespace

int main()
{
    // Configurazione: la chiusura parziale deve poter vedere il micro stabile e
    // non deve mai durare una corsa intera.
    auto c = config();
    assert(c.validate() == ESP_OK);
    c.exercise_close_max_ms = c.feedback_settle_ms; assert(c.validate() == ESP_ERR_INVALID_ARG);
    c = config(); c.exercise_close_max_ms = c.travel_ms; assert(c.validate() == ESP_ERR_INVALID_ARG);

    levels_for(100.0);
    auto valve = ValveActuator::create(config());
    assert(valve);
    current = valve.get();

    // Rifiutato finche' la posizione non e' Open e confermata.
    assert(valve->exercise() == ESP_ERR_INVALID_STATE);  // Unknown al boot
    reset_open(*valve, false);
    fake_gpio_levels[7] = 0; fake_gpio_levels[8] = 0;   // BothActive: feedback guasto
    valve->sample_feedback(); fake_ticks += 400; valve->sample_feedback();
    assert(valve->exercise() == ESP_ERR_INVALID_STATE);

    // Esercizio riuscito: la sfera scende sotto l'80 %, mai sotto la meta', e
    // torna tutta aperta con lo stato Open confermato.
    reset_open(*valve, false);
    fake_delay = physics;
    valve->run_exercise();
    fake_delay = {};
    assert(valve->snapshot().exercise == ValveExercise::Ok);
    assert(!valve->snapshot().seized);
    assert(valve->state() == ValveState::Open);
    assert(ball.lowest < 80.0 && ball.lowest > 50.0);
    assert(ball.position > 99.0);
    assert(!valve->enable_.active && !valve->dir_.active);

    // Valvola bloccata: il micro non commuta entro exercise_close_max_ms.
    reset_open(*valve, true);
    TickType_t started = fake_ticks;
    fake_delay = physics;
    valve->run_exercise();
    fake_delay = {};
    assert(valve->snapshot().exercise == ValveExercise::Seized);
    assert(valve->snapshot().seized);
    assert(fake_ticks - started >= valve->cfg_.exercise_close_max_ms);
    assert(valve->state() == ValveState::Open);  // non si e' mai mossa dal lato aperto
    assert(!valve->enable_.active && !valve->dir_.active);

    // Una chiusura completa che fa commutare il micro prova il movimento: la
    // segnalazione decade. Sbloccata la sfera, chiusura e riapertura reali.
    ball.seized = false;
    fake_delay = physics;
    valve->run_manoeuvre(ValveTarget::Closed, false);
    fake_delay = {};
    assert(valve->state() == ValveState::Closed);
    assert(!valve->snapshot().seized);

    // Allarme perdita durante l'esercizio: la chiusura forzata lo interrompe
    // subito e resta in coda come manovra di emergenza.
    reset_open(*valve, false);
    valve->manoeuvre_active_ = true;
    valve->active_target_ = ValveTarget::Open;
    valve->active_force_ = false;
    started = fake_ticks;
    bool requested = false;
    fake_delay = [&] {
        physics();
        if (!requested && fake_ticks - started >= 1000) {
            requested = true;
            assert(valve->request(ValveTarget::Closed, true) == ESP_OK);
        }
    };
    valve->run_exercise();
    fake_delay = {};
    valve->manoeuvre_active_ = false;
    assert(valve->snapshot().exercise == ValveExercise::Aborted);
    assert(valve->state() == ValveState::Unknown);
    assert(valve->pending_ && valve->pending_force_ && valve->pending_target_ == ValveTarget::Closed);
    assert(fake_ticks - started < 1200);  // nessuna attesa della fine dell'esercizio
    assert(!valve->enable_.active);
    valve->pending_ = false;
    valve->pending_force_ = false;

    // Un comando ordinario sostituisce un esercizio ancora in coda.
    reset_open(*valve, false);
    assert(valve->exercise() == ESP_OK);
    assert(valve->pending_ && valve->pending_exercise_);
    assert(valve->exercise() == ESP_ERR_INVALID_STATE);  // gia' in coda
    assert(valve->request(ValveTarget::Closed) == ESP_OK);
    assert(valve->pending_ && !valve->pending_exercise_ && valve->pending_target_ == ValveTarget::Closed);
    assert(valve->stop() == ESP_OK);
    assert(!valve->pending_ && !valve->pending_exercise_);

    // Percorso completo dalla coda del task: exercise() -> task_main -> Ok.
    reset_open(*valve, false);
    valve->abort_ = false;
    valve->running_ = true;
    assert(valve->exercise() == ESP_OK);
    int loops = 0;
    fake_delay = physics;
    fake_wait = [&] { physics(); if (++loops == 3) valve->running_ = false; };
    valve->task_main();
    fake_wait = {};
    fake_delay = {};
    assert(valve->snapshot().exercise == ValveExercise::Ok);
    assert(valve->state() == ValveState::Open && !valve->manoeuvre_active_ && !valve->pending_);

    // Una valvola chiusa non si esercita: aprirla sarebbe un'azione non richiesta.
    valve->set_state(ValveState::Closed);
    assert(valve->exercise() == ESP_ERR_INVALID_STATE);

    current = nullptr;
    puts("Valve exercise: partial close, seized detection, emergency abort and queueing passed");
}
