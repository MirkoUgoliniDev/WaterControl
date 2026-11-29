#include "fake.hpp"
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <future>
#include <thread>
#include "meter_panda.hpp"
#define private public
#include "../../components/valve_3point/valve_3point.hpp"
#undef private
#include "../../main/control_interlock.hpp"

using namespace watercontrol;
using namespace std::chrono_literals;

struct AlarmBarrier {
    ValveActuator* valve;
    std::mutex mutex;
    std::condition_variable cv;
    bool entered = false;
    bool released = false;
    static void callback(const LeakEvent& event, void* context)
    {
        auto& barrier = *static_cast<AlarmBarrier*>(context);
        std::unique_lock lock(barrier.mutex);
        barrier.entered = true;
        barrier.cv.notify_all();
        assert(barrier.cv.wait_for(lock, 2s, [&] { return barrier.released; }));
        lock.unlock();
        if (event.auto_close_requested) assert(barrier.valve->close(true) == ESP_OK);
    }
    void wait()
    {
        std::unique_lock lock(mutex);
        assert(cv.wait_for(lock, 2s, [&] { return entered; }));
    }
    void release()
    {
        std::lock_guard lock(mutex);
        released = true;
        cv.notify_all();
    }
};

static void alarm_race(bool acknowledge)
{
    ValveConfig valve_config;
    valve_config.dir_gpio = 5;
    valve_config.enable_gpio = 6;
    auto valve = ValveActuator::create(valve_config);
    assert(valve);
    LeakGuardConfig leak_config;
    leak_config.volume_limit_m3 = 0.1f;
    leak_config.auto_close = true;
    LeakGuard leak(leak_config);
    ControlInterlock control(leak, valve.get());
    AlarmBarrier barrier{valve.get()};
    leak.set_callback(AlarmBarrier::callback, &barrier);
    MeterReading reading;
    reading.valid = true;
    reading.flow_m3h = 1;
    reading.timestamp_us = 1000000;
    control.update(reading);
    reading.total_m3 = 1;
    reading.timestamp_us = 2000000;
    auto sensor = std::async(std::launch::async, [&] { control.update(reading); });
    barrier.wait(); // alarm raised, closure callback deliberately descheduled
    std::promise<void> started;
    auto command = std::async(std::launch::async, [&] {
        started.set_value();
        if (acknowledge) { control.acknowledge(); return ESP_OK; }
        return control.open();
    });
    started.get_future().wait();
    // The command must not overtake the safety action still in flight.
    assert(command.wait_for(40ms) == std::future_status::timeout);
    barrier.release();
    assert(sensor.wait_for(2s) == std::future_status::ready);
    sensor.get();
    assert(command.wait_for(2s) == std::future_status::ready);
    assert(command.get() == (acknowledge ? ESP_OK : ESP_ERR_INVALID_STATE));
    assert(valve->pending_ && valve->pending_target_ == ValveTarget::Closed);
    assert(valve->pending_force_);
    assert(leak.alarm_latched() != acknowledge);
}

static void recovered_meter_closes()
{
    ValveConfig vc; vc.dir_gpio = 5; vc.enable_gpio = 6;
    auto valve = ValveActuator::create(vc); assert(valve);
    valve->state_ = ValveState::Open;
    LeakGuardConfig cfg; cfg.auto_close = true;
    cfg.volume_limit_m3 = 0.5f; cfg.meter_silence_s = 10;
    LeakGuard leak(cfg);
    ControlInterlock control(leak, valve.get());
    struct Context { LeakGuard* leak; ValveActuator* valve; unsigned closures = 0; } ctx{&leak, valve.get()};
    leak.set_callback([](const LeakEvent& event, void* arg) {
        auto& c = *static_cast<Context*>(arg);
        assert(c.leak->alarm_pending(event.seq));
        if (event.auto_close_requested) {
            assert(c.valve->close(true) == ESP_OK);
            ++c.closures;
        }
    }, &ctx);
    control.tick(0); control.tick(10000000);
    assert(control.open() == ESP_ERR_INVALID_STATE && !control.prepare_reboot());
    MeterReading reading; reading.valid = true; reading.flow_m3h = 10;
    reading.timestamp_us = 11000000; reading.total_m3 = 1;
    control.update(reading);
    reading.timestamp_us = 12000000; reading.total_m3 = 2;
    control.update(reading);
    assert(ctx.closures == 1 && leak.reason() == LeakReason::VolumeLimit);
    assert(valve->pending_ && valve->pending_force_ && valve->pending_target_ == ValveTarget::Closed);
    // Remove queued actuator work to verify that the alarm latch itself,
    // independently of a busy valve, still prevents opening and reboot.
    assert(valve->stop() == ESP_OK);
    assert(control.open() == ESP_ERR_INVALID_STATE && !control.prepare_reboot());
    control.acknowledge();
    assert(control.prepare_reboot());
}

static void explicit_valve_fault_recovery()
{
    ValveConfig vc; vc.dir_gpio = 5; vc.enable_gpio = 6;
    auto valve = ValveActuator::create(vc); assert(valve);
    LeakGuardConfig cfg; cfg.meter_silence_s = 1;
    LeakGuard leak(cfg);
    ControlInterlock control(leak, valve.get());
    valve->state_ = ValveState::Fault;
    assert(control.open() == ESP_ERR_INVALID_STATE);   // apertura negata in Fault
    assert(control.close() == ESP_OK && valve->pending_); // la chiusura, direzione sicura, no
    assert(valve->stop() == ESP_OK && !valve->pending_);
    valve->state_ = ValveState::Fault;
    assert(control.reset_valve_fault() == ESP_OK);
    assert(valve->state() == ValveState::Unknown && !valve->pending_);
    assert(!valve->enable_.active && !valve->dir_.active); // recovery never moves
    assert(control.close() == ESP_OK); // next explicit manoeuvre can re-reference
    assert(control.reset_valve_fault() == ESP_ERR_INVALID_STATE); // queued work
    assert(valve->stop() == ESP_OK);
    valve->state_ = ValveState::Fault;
    valve->manoeuvre_active_ = true;
    assert(control.reset_valve_fault() == ESP_ERR_INVALID_STATE);
    valve->manoeuvre_active_ = false;
    assert(control.prepare_reboot());
    assert(control.reset_valve_fault() == ESP_ERR_INVALID_STATE);
    control.cancel_reboot();
    control.tick(0); control.tick(1000000);
    assert(control.reset_valve_fault() == ESP_ERR_INVALID_STATE);
    control.set_enabled(false);
    assert(control.reset_valve_fault() == ESP_ERR_INVALID_STATE); // alarm still latched
    assert(valve->state() == ValveState::Fault);
    control.acknowledge();
    assert(control.reset_valve_fault() == ESP_OK);
    valve->state_ = ValveState::Fault;
    valve->running_ = false;
    assert(control.reset_valve_fault() == ESP_ERR_INVALID_STATE); // shutdown
    assert(valve->state() == ValveState::Fault);
    ControlInterlock absent(leak, nullptr);
    assert(absent.reset_valve_fault() == ESP_ERR_INVALID_STATE);
}

int main()
{
    explicit_valve_fault_recovery();
    recovered_meter_closes();
    alarm_race(false);
    alarm_race(true);
    LeakGuardConfig cfg;
    cfg.meter_silence_s = 1;
    LeakGuard leak(cfg);
    ControlInterlock control(leak, nullptr);
    control.tick(0);
    control.tick(1000000);
    assert(leak.alarm_latched());
    control.set_enabled(false);
    control.set_enabled(false);
    assert(!control.prepare_reboot()); // disabled does not acknowledge an alarm
    bool restarted = false;
    assert(control.commit_reboot([&] { restarted = true; return ESP_OK; }) == ESP_ERR_INVALID_STATE);
    assert(!restarted);
    control.acknowledge();
    assert(control.prepare_reboot());
    assert(control.commit_reboot([&] { restarted = true; return ESP_OK; }) == ESP_OK);
    assert(restarted);
    assert(control.open() == ESP_ERR_INVALID_STATE); // missing actuator

    // The reset action itself holds the gate: a reading cannot raise an alarm
    // between the last check and the actual reset operation.
    LeakGuard protected_leak(cfg);
    ControlInterlock protected_control(protected_leak, nullptr);
    protected_control.tick(0);
    AlarmBarrier reset_barrier{nullptr};
    auto reset = std::async(std::launch::async, [&] {
        return protected_control.commit_reboot([&] {
            AlarmBarrier::callback(LeakEvent{}, &reset_barrier);
            return ESP_FAIL; // simulated reset returns so the test can finish
        });
    });
    reset_barrier.wait();
    std::promise<void> ticking;
    auto tick = std::async(std::launch::async, [&] {
        ticking.set_value();
        protected_control.tick(1000000);
    });
    ticking.get_future().wait();
    assert(tick.wait_for(40ms) == std::future_status::timeout);
    reset_barrier.release();
    assert(reset.wait_for(2s) == std::future_status::ready);
    assert(reset.get() == ESP_FAIL);
    assert(tick.wait_for(2s) == std::future_status::ready);
    tick.get();
    assert(protected_leak.alarm_latched());
    std::puts("Application interlock tests passed");
}
