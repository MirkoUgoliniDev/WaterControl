#include "fake.hpp"
#include <cassert>
#define private public
#include "../../components/valve_3point/valve_3point.hpp"
#undef private
#include "../../components/valve_3point/valve_3point.cpp"

using namespace watercontrol;
using namespace watercontrol::raii;

static void levels(int gpio7, int gpio8)
{
    fake_gpio_levels[7] = gpio7;
    fake_gpio_levels[8] = gpio8;
}

static ValveConfig config()
{
    ValveConfig c;
    c.dir_gpio = 5;
    c.enable_gpio = 6;
    c.aux_gpio = 7;
    c.aux_complement_gpio = 8;
    return c;
}

static void stable(ValveActuator& valve, int primary, int complement)
{
    levels(primary, complement);
    valve.sample_feedback();
    fake_ticks += valve.cfg_.feedback_settle_ms;
    valve.sample_feedback();
}

int main()
{
    // Reject unavailable/aliased inputs before configuring either relay.
    auto c = config();
    assert(c.validate() == ESP_OK);
    c.aux_complement_gpio = 7; assert(c.validate() == ESP_ERR_INVALID_ARG);
    c.aux_complement_gpio = 6; assert(c.validate() == ESP_ERR_INVALID_ARG);
    c.aux_complement_gpio = 49; assert(c.validate() == ESP_ERR_INVALID_ARG);
    c = config(); c.aux_gpio = GPIO_NUM_NC; assert(c.validate() == ESP_ERR_INVALID_ARG);
    c = config(); c.feedback_settle_ms = 0; assert(c.validate() == ESP_ERR_INVALID_ARG);

    levels(0, 1);
    auto valve = ValveActuator::create(config());
    assert(valve && fake_gpio_inputs[7] && fake_gpio_inputs[8]);
    assert(valve->state() == ValveState::Unknown);
    assert(valve->snapshot().feedback == ValveFeedback::Settling);
    stable(*valve, 0, 1);
    assert(valve->snapshot().feedback == ValveFeedback::OpenSide);
    assert(valve->state() == ValveState::Unknown); // even with a valid pair at boot

    // The RC overlap must not produce a persistent fault.
    levels(0, 0); valve->sample_feedback();
    fake_ticks += 200; valve->sample_feedback();
    assert(!feedback_fault(valve->snapshot().feedback));
    stable(*valve, 1, 0);
    assert(valve->snapshot().feedback == ValveFeedback::NotOpenSide);
    assert(valve->state() == ValveState::Unknown); // GPIO8 is not a closed limit switch

    stable(*valve, 0, 0);
    assert(valve->snapshot().feedback == ValveFeedback::BothActive);
    assert(feedback_fault(valve->snapshot().feedback));
    stable(*valve, 1, 1);
    assert(valve->snapshot().feedback == ValveFeedback::NeitherActive);
    levels(1, 0); valve->sample_feedback();
    fake_ticks += 200; valve->sample_feedback();
    assert(valve->snapshot().feedback_fault); // recovery is filtered too
    stable(*valve, 1, 0);
    assert(!feedback_fault(valve->snapshot().feedback));
    assert(!valve->snapshot().feedback_fault);

    // GPIO8 alone influences the result, even with GPIO7 unchanged.
    stable(*valve, 1, 1);
    assert(feedback_fault(valve->snapshot().feedback));
    stable(*valve, 1, 0);
    valve->set_state(ValveState::Closed);
    stable(*valve, 0, 1);
    assert(valve->state() == ValveState::Unknown); // unexpected change while idle

    // Continuous polling and change callback work without a movement request.
    int updates = 0;
    valve->set_state_callback([](ValveState, void* p){ ++*static_cast<int*>(p); }, &updates);
    int polls = 0;
    fake_wait = [&] {
        fake_ticks += 20;
        levels(0, 0);
        if (++polls == 24) valve->running_ = false;
    };
    valve->task_main(); fake_wait = {};
    assert(updates >= 2 && valve->snapshot().feedback == ValveFeedback::BothActive);
    valve->set_state_callback(nullptr, nullptr);

    // Normal close: opposite contact settles, but the whole travel time plus the
    // close margin is required (a 50 Hz synchronous motor may need ~12 s).
    stable(*valve, 0, 1);
    auto started = fake_ticks;
    bool powered_after_travel = false;
    fake_delay = [&] {
        if (fake_ticks - started >= 1000) levels(1, 0);
        if (fake_ticks - started > valve->cfg_.travel_ms + 100 && valve->enable_.active)
            powered_after_travel = true;
    };
    valve->run_manoeuvre(ValveTarget::Closed, false); fake_delay = {};
    assert(valve->state() == ValveState::Closed && powered_after_travel);
    assert(fake_ticks - started >= valve->cfg_.travel_ms + valve->cfg_.close_margin_ms);
    assert(fake_ticks - started < valve->cfg_.timeout_ms);
    assert(!valve->enable_.active && !valve->dir_.active);

    // Stuck open-side feedback must NOT abort an ordinary close halfway: the
    // valve would be left half open, in Fault, and never closable by hand.
    // The travel completes on time and the result is Unknown (contacts disagree).
    stable(*valve, 0, 1);
    started = fake_ticks;
    valve->run_manoeuvre(ValveTarget::Closed, false);
    assert(fake_ticks - started >= 10000);
    assert(valve->state() == ValveState::Unknown);
    assert(!valve->enable_.active && !valve->dir_.active);

    // The same failure must NOT abort a forced emergency closure halfway.
    started = fake_ticks;
    valve->run_manoeuvre(ValveTarget::Closed, true);
    assert(fake_ticks - started >= 10000);
    assert(valve->state() == ValveState::Unknown);
    assert(!valve->enable_.active && !valve->dir_.active);

    // Missing feedback cannot be published as a confirmed open position.
    stable(*valve, 1, 1);
    valve->run_manoeuvre(ValveTarget::Open, false);
    assert(valve->state() == ValveState::Unknown);

    // Normal opening waits for a stable pair and the remaining travel margin.
    stable(*valve, 1, 0);
    started = fake_ticks;
    fake_delay = [&] { if (fake_ticks - started >= 8000) levels(0, 1); };
    valve->run_manoeuvre(ValveTarget::Open, false); fake_delay = {};
    assert(valve->state() == ValveState::Open && fake_ticks - started >= 10900);
    assert(!valve->enable_.active && !valve->dir_.active);

    // A previously observed opening signal cannot remain latched after its loss.
    uint32_t seen = 100;
    stable(*valve, 1, 0);
    assert(valve->evaluate(ValveTarget::Open, 500, seen) == ValveActuator::Progress::Running);
    assert(seen == UINT32_MAX);
    stable(*valve, 0, 0);
    assert(valve->completed_state(ValveTarget::Closed) == ValveState::Unknown);

    // Unsigned tick wrap must not bypass or stall the stability window.
    fake_ticks = UINT32_MAX - 100;
    levels(1, 0); valve->sample_feedback();
    fake_ticks += 399; valve->sample_feedback();
    assert(valve->snapshot().feedback == ValveFeedback::Settling);
    ++fake_ticks; valve->sample_feedback();
    assert(valve->snapshot().feedback == ValveFeedback::NotOpenSide);
    puts("Dual valve feedback: inputs, filtering, idle monitoring, travel, failures and emergency closure passed");
}
