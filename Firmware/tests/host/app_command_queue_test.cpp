#include "fake.hpp"
#include <cassert>
#include "../../main/app_command_queue.hpp"
#define private public
#include "../../components/valve_3point/valve_3point.hpp"
#undef private
#include "../../main/control_interlock.hpp"

using namespace watercontrol;

static AppCommand message(HaCommand command) { return {command, {}}; }

static void ack_order(bool ack_first)
{
    ValveConfig config;
    config.dir_gpio = 5;
    config.enable_gpio = 6;
    auto valve = ValveActuator::create(config);
    assert(valve);
    LeakGuardConfig leak_config;
    leak_config.meter_silence_s = 1;
    LeakGuard leak(leak_config);
    ControlInterlock control(leak, valve.get());
    control.tick(0);
    control.tick(1000000);
    assert(leak.alarm_latched());

    AppCommandQueue queue;
    assert(queue.push(message(ack_first ? HaCommand::LeakAcknowledge : HaCommand::ValveOpen)));
    assert(queue.push(message(ack_first ? HaCommand::ValveOpen : HaCommand::LeakAcknowledge)));
    AppCommand next;
    esp_err_t open_result = ESP_FAIL;
    while (queue.pop(next)) {
        if (next.command == HaCommand::LeakAcknowledge) control.acknowledge();
        else open_result = control.open();
    }
    assert(open_result == (ack_first ? ESP_OK : ESP_ERR_INVALID_STATE));
    assert(valve->pending_ == ack_first);

    // Queue admission does not bypass a forced close already owned by the
    // actuator, even when the leak latch has subsequently been acknowledged.
    assert(valve->close(true) == ESP_OK);
    assert(queue.push(message(HaCommand::ValveOpen)));
    assert(queue.pop(next));
    assert(control.open() == ESP_ERR_INVALID_STATE);
    assert(valve->pending_force_ && valve->pending_target_ == ValveTarget::Closed);
}

int main()
{
    for (const auto target : {HaCommand::ValveClose, HaCommand::ValveOpen}) {
        AppCommandQueue queue;
        AppCommand next;
        assert(queue.push(message(target)));
        for (size_t i = 0; i < AppCommandQueue::kAuxiliaryCapacity; ++i)
            assert(queue.push(message(HaCommand::OtaCheck)));
        assert(!queue.push(message(HaCommand::OtaInstall)));
        assert(queue.pop(next) && next.command == target);
        for (size_t i = 0; i < AppCommandQueue::kAuxiliaryCapacity; ++i)
            assert(queue.pop(next) && next.command == HaCommand::OtaCheck);
        assert(!queue.pending() && !queue.pop(next));
    }

    // Repeated replacements never consume auxiliary slots. The NEW arrival
    // position must preserve ACK/OPEN order, including after FIFO wraparound.
    AppCommandQueue queue;
    AppCommand next;
    for (int round = 0; round < 1024; ++round) {
        assert(queue.push(message(HaCommand::ValveOpen)));
        assert(queue.push(message(HaCommand::LeakAcknowledge)));
        assert(queue.push(message(HaCommand::ValveClose)));
        assert(queue.pop(next) && next.command == HaCommand::LeakAcknowledge);
        assert(queue.pending()); // reboot remains blocked by valve-only work
        assert(queue.pop(next) && next.command == HaCommand::ValveClose);
        assert(!queue.pending());
    }

    for (size_t i = 0; i < AppCommandQueue::kAuxiliaryCapacity; ++i) {
        auto url = message(HaCommand::OtaFromUrl);
        std::snprintf(url.args.url, sizeof(url.args.url), "http://host/%u.bin", unsigned(i));
        assert(queue.push(url));
    }
    assert(!queue.push(message(HaCommand::LeakAcknowledge)));
    for (int i = 0; i < 4096; ++i)
        assert(queue.push(message(i % 2 ? HaCommand::ValveClose : HaCommand::ValveOpen)));
    for (size_t i = 0; i < AppCommandQueue::kAuxiliaryCapacity; ++i) {
        assert(queue.pop(next) && next.command == HaCommand::OtaFromUrl);
        char expected[160];
        std::snprintf(expected, sizeof(expected), "http://host/%u.bin", unsigned(i));
        assert(std::strcmp(next.args.url, expected) == 0);
    }
    assert(queue.pending()); // auxiliaries drained; last target still visible
    assert(queue.pop(next) && next.command == HaCommand::ValveClose);
    assert(!queue.pending());

    // Interleave arrivals with draining across many physical ring wraps.
    for (int round = 0; round < 64; ++round) {
        assert(queue.push(message(HaCommand::OtaCheck)));
        assert(queue.push(message(HaCommand::LeakAcknowledge)));
        assert(queue.push(message(HaCommand::ValveOpen)));
        assert(queue.pop(next) && next.command == HaCommand::OtaCheck);
        assert(queue.push(message(HaCommand::OtaConfirm)));
        assert(queue.push(message(HaCommand::ValveClose)));
        assert(queue.pop(next) && next.command == HaCommand::LeakAcknowledge);
        assert(queue.push(message(HaCommand::LeakEnable)));
        assert(queue.pop(next) && next.command == HaCommand::OtaConfirm);
        assert(queue.pop(next) && next.command == HaCommand::ValveClose);
        assert(queue.pending()); // the auxiliary request still blocks reboot
        assert(queue.pop(next) && next.command == HaCommand::LeakEnable);
        assert(!queue.pending());
    }

    ack_order(true);
    ack_order(false);
    std::puts("Application command queue: protected target, FIFO order, overflow, pending and interlock tests passed");
}
