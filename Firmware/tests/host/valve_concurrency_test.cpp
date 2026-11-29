#include "fake.hpp"
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <future>
#define private public
#include "../../components/valve_3point/valve_3point.hpp"
#undef private
#include "../../components/valve_3point/valve_3point.cpp"

using namespace watercontrol;
using namespace watercontrol::raii;
using namespace std::chrono_literals;

static void emergency_at_enable()
{
    ValveConfig cfg; cfg.dir_gpio = 5; cfg.enable_gpio = 6;
    auto valve = ValveActuator::create(cfg); assert(valve);
    valve->manoeuvre_active_ = true;
    valve->active_target_ = ValveTarget::Open;

    std::mutex mutex;
    std::condition_variable cv;
    bool at_enable = false, release = false;
    fake_gpio_write_hook = [&](const GpioOut* pin, bool active) {
        if (pin != &valve->enable_ || !active) return;
        std::unique_lock lock(mutex);
        at_enable = true;
        cv.notify_all();
        assert(cv.wait_for(lock, 2s, [&] { return release; }));
    };
    auto moving = std::async(std::launch::async, [&] {
        valve->run_manoeuvre(ValveTarget::Open, false);
    });
    {
        std::unique_lock lock(mutex);
        assert(cv.wait_for(lock, 2s, [&] { return at_enable; }));
    }
    std::promise<void> commanding;
    auto emergency = std::async(std::launch::async, [&] {
        commanding.set_value();
        return valve->close(true);
    });
    commanding.get_future().wait();
    // A command cannot be accepted between the final abort check and K2's
    // write: either it aborts beforehand, or it follows the completed write.
    const auto command_status = emergency.wait_for(40ms);
    {
        std::lock_guard lock(mutex);
        release = true;
        cv.notify_all();
    }
    assert(emergency.wait_for(2s) == std::future_status::ready);
    assert(emergency.get() == ESP_OK);
    assert(moving.wait_for(2s) == std::future_status::ready);
    moving.get();
    fake_gpio_write_hook = {};
    assert(command_status == std::future_status::timeout);
    assert(valve->pending_ && valve->pending_force_);
    assert(valve->pending_target_ == ValveTarget::Closed);
    assert(!valve->enable_.active);
}

static void ordinary_latest_target()
{
    for (bool initially_open : {false, true}) {
        for (bool dispatched : {false, true}) {
            ValveConfig cfg; cfg.dir_gpio = 5; cfg.enable_gpio = 6;
            auto valve = ValveActuator::create(cfg); assert(valve);
            const auto initial = initially_open ? ValveState::Open : ValveState::Closed;
            const auto wanted = initially_open ? ValveTarget::Open : ValveTarget::Closed;
            const auto opposite = initially_open ? ValveTarget::Closed : ValveTarget::Open;
            valve->state_ = initial;
            assert(valve->request(opposite, false) == ESP_OK);
            if (dispatched) {
                // Reproduce the mutex-protected dequeue before run_manoeuvre
                // publishes Opening/Closing: state still reports initial.
                valve->pending_ = false;
                valve->manoeuvre_active_ = true;
                valve->active_target_ = opposite;
                valve->active_force_ = false;
                valve->abort_ = false;
            }
            assert(valve->request(wanted, false) == ESP_OK);
            if (dispatched) {
                assert(valve->pending_ && valve->pending_target_ == wanted);
                valve->run_manoeuvre(opposite, false);
                valve->manoeuvre_active_ = false;
            } else {
                assert(!valve->pending_);
                assert(valve->wait_idle(1) == ESP_OK);
            }
            unsigned polls = 0;
            fake_wait = [&] { if (++polls == 2) valve->running_ = false; };
            valve->task_main(); fake_wait = {};
            assert(valve->state() == initial && !valve->pending_);
            assert(!valve->enable_.active && !valve->dir_.active);
        }
    }
    ValveConfig cfg; cfg.dir_gpio = 5; cfg.enable_gpio = 6;
    auto valve = ValveActuator::create(cfg); assert(valve);
    valve->state_ = ValveState::Closed;
    assert(valve->close(true) == ESP_OK);
    assert(valve->open() == ESP_ERR_INVALID_STATE);
    assert(valve->close() == ESP_OK);
    assert(valve->pending_ && valve->pending_force_);
}

int main()
{
    ordinary_latest_target();
    emergency_at_enable();
    ValveConfig cfg; cfg.dir_gpio = 5; cfg.enable_gpio = 6;
    cfg.task_core = portNUM_PROCESSORS; assert(cfg.validate() == ESP_ERR_INVALID_ARG);
    cfg.task_core = tskNO_AFFINITY;
    cfg.task_stack = 0; assert(cfg.validate() == ESP_ERR_INVALID_ARG); cfg.task_stack = 3072;
    cfg.task_priority = configMAX_PRIORITIES; assert(cfg.validate() == ESP_ERR_INVALID_ARG);
    cfg.task_priority = 5;
    auto valve = ValveActuator::create(cfg); assert(valve);

    // request races exactly after the waiter has acquired the idle token.
    unsigned takes = 0;
    fake_semaphore_take_hook = [&] {
        if (++takes == 1) assert(valve->open() == ESP_OK);
        else fake_ticks += 20;
    };
    assert(valve->wait_idle(20) == ESP_ERR_TIMEOUT);
    fake_semaphore_take_hook = {};
    assert(valve->pending_);

    // A request accepted during a manoeuvre must not execute if that
    // manoeuvre subsequently enters Fault before the queue is consumed.
    valve->state_ = ValveState::Fault;
    unsigned polls = 0;
    fake_wait = [&] { if (++polls == 2) valve->running_ = false; };
    valve->task_main(); fake_wait = {};
    assert(valve->state() == ValveState::Fault && !valve->pending_);
    assert(!valve->enable_.active && !valve->dir_.active);

    // Destructor stop can land after outer running_ check and before dispatch.
    valve->running_ = true; valve->pending_ = true; valve->pending_force_ = true;
    valve->pending_target_ = ValveTarget::Open;
    valve->aux_.configure(7, false);
    valve->feedback_candidate_ = ValveFeedback::Unavailable;
    valve->set_state_callback([](ValveState, void* ctx) {
        auto& v = *static_cast<ValveActuator*>(ctx);
        v.running_ = false; v.abort_ = true;
    }, valve.get());
    fake_ticks += cfg.feedback_settle_ms;
    valve->task_main();
    assert(valve->pending_ && valve->abort_ && !valve->enable_.active);
    valve->set_state_callback(nullptr, nullptr);
    puts("Valve: latest ordinary target, atomic enable/emergency, idle/request, queued fault and stop-before-dispatch passed");
}
