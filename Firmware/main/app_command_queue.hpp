#pragma once

#include <array>
#include <cstddef>
#include "ha_mqtt.hpp"

namespace watercontrol {

struct AppCommand {
    HaCommand command{};
    HaCommandArgs args{};
};

// All operations require the application's command_gate. No allocation, waits
// or callbacks occur here. Own this buffer on the heap, not app_main's stack.
class AppCommandQueue {
public:
    static constexpr size_t kAuxiliaryCapacity = 16;
    static constexpr size_t kMaxPending = kAuxiliaryCapacity + 1;

    bool push(const AppCommand& message)
    {
        if (message.command == HaCommand::ValveOpen || message.command == HaCommand::ValveClose) {
            valve_ = message;
            valve_pending_ = true;
            // The replacement takes its NEW arrival position. In particular,
            // OPEN then ACK must not become ACK then OPEN during draining.
            before_valve_ = count_;
            return true;
        }
        // Never evict accepted work (including ACK) to admit an OTA burst.
        if (count_ == kAuxiliaryCapacity) return false;
        auxiliary_[(head_ + count_) % kAuxiliaryCapacity] = message;
        ++count_;
        return true;
    }

    bool pop(AppCommand& message)
    {
        if (valve_pending_ && before_valve_ == 0) {
            message = valve_;
            valve_pending_ = false;
            return true;
        }
        if (count_ == 0) return false;
        message = auxiliary_[head_];
        head_ = (head_ + 1) % kAuxiliaryCapacity;
        --count_;
        if (valve_pending_) --before_valve_;
        return true;
    }

    bool pending() const { return valve_pending_ || count_ != 0; }

private:
    std::array<AppCommand, kAuxiliaryCapacity> auxiliary_{};
    AppCommand valve_{};
    size_t head_ = 0;
    size_t count_ = 0;
    size_t before_valve_ = 0;
    bool valve_pending_ = false;
};

} // namespace watercontrol
