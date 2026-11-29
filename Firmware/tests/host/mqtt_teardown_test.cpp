#include "fake.hpp"
#include <cassert>
#define private public
#include "../../components/ha_mqtt/ha_mqtt.hpp"
#undef private
#include "../../components/ha_mqtt/ha_mqtt.cpp"
using namespace watercontrol;

int main()
{
    // Simulate broker semantics: DISCONNECT cancels the will; a closed socket
    // publishes retained offline, regardless of any unsent online in outbox.
    bool socket_open = false;
    std::string retained = "online";
    int closes = 0;
    fake_transport_close_hook = [&] {
        ++closes;
        if (socket_open) retained = "offline";
        socket_open = false;
    };
    fake_mqtt_stop_hook = [&] {
        // A graceful stop with an open socket would leave retained online.
        assert(!socket_open);
        fake_mqtt_state = MQTT_CLIENT_STATE_DISCONNECTED;
    };
    const auto connect = [&] {
        fake_mqtt_event_handler(fake_mqtt_event_ctx, nullptr, MQTT_EVENT_BEFORE_CONNECT, nullptr);
        socket_open = true;
        fake_mqtt_state = MQTT_CLIENT_STATE_CONNECTED;
        fake_mqtt_event_handler(fake_mqtt_event_ctx, nullptr, MQTT_EVENT_CONNECTED, nullptr);
    };
    HaMqttConfig config;
    auto mqtt = HaMqtt::create(config);
    connect();
    assert(mqtt->publish_availability(true)); // Online still waiting in outbox.
    fake_enqueue_fail = true; // Full outbox must not prevent offline teardown.
    fake_mqtt_custom_failures = 2; // A full event queue is transient too.
    const int calls = fake_mqtt_custom_calls;
    mqtt.reset();
    assert(retained == "offline" && closes == 1);
    assert(fake_mqtt_custom_calls == calls + 3);
    assert(fake_mqtt_stops == 1 && fake_mqtt_destroys == 1);
    fake_enqueue_fail = false;

    // If a reconnect wins the race with stop, CONNECTED closes that new socket
    // immediately, suppressing snapshot/commands and keeping LWT effective.
    mqtt = HaMqtt::create(config);
    connect();
    auto* instance = mqtt.get();
    int commands = 0;
    mqtt->set_command_callback([](HaCommand, const HaCommandArgs&, void* p) {
        ++*static_cast<int*>(p);
    }, &commands);
    fake_mqtt_stop_hook = [&] {
        connect();
        assert(!socket_open && !instance->connected());
        assert(!instance->take_snapshot_request());
        assert(!instance->publish_availability(true));
        char topic[] = "watercontrol/watercontrol/valve/set", payload[] = "OPEN";
        esp_mqtt_event_t event{};
        event.topic = topic; event.topic_len = sizeof(topic) - 1;
        event.data = payload; event.data_len = event.total_data_len = 4;
        instance->on_data(event);
        assert(commands == 0);
        fake_mqtt_state = MQTT_CLIENT_STATE_DISCONNECTED;
    };
    mqtt.reset();
    assert(retained == "offline" && closes == 3);
    fake_mqtt_stop_hook = {};

    // Multiple semaphore timeouts must not enqueue duplicate USER events:
    // reserve the other queue slot for SDK events such as BEFORE_CONNECT.
    mqtt = HaMqtt::create(config);
    connect();
    const int pending_before = fake_mqtt_custom_calls;
    fake_mqtt_custom_hook = [] {};
    int waits = 0;
    raii::fake_semaphore_take_hook = [&] {
        raii::fake_semaphore_take_result = ++waits == 3;
        if (waits == 3) {
            fake_mqtt_event_handler(fake_mqtt_event_ctx, nullptr, MQTT_USER_EVENT, nullptr);
            fake_mqtt_state = MQTT_CLIENT_STATE_DISCONNECTED;
        }
    };
    mqtt.reset();
    assert(waits == 3 && fake_mqtt_custom_calls == pending_before + 1);
    fake_mqtt_custom_hook = {};
    raii::fake_semaphore_take_hook = {};
    raii::fake_semaphore_take_result = true;

    // A queued USER may run during INIT, after the SDK destroys the old
    // transport and before queued BEFORE_CONNECT refreshes the cached pointer.
    mqtt = HaMqtt::create(config);
    mqtt->shutting_down_ = true;
    mqtt->transport_ = reinterpret_cast<void*>(0xdead); // Deliberately stale.
    fake_mqtt_state = MQTT_CLIENT_STATE_INIT;
    const int previous_closes = closes;
    HaMqtt::event_handler(mqtt.get(), nullptr, MQTT_USER_EVENT, nullptr);
    assert(closes == previous_closes);
    connect(); // BEFORE_CONNECT refreshes, then CONNECTED closes new socket.
    assert(mqtt->transport_ == reinterpret_cast<void*>(2));
    assert(closes == previous_closes + 1 && !socket_open);
    fake_mqtt_state = MQTT_CLIENT_STATE_DISCONNECTED;
    mqtt.reset();

    // A disconnected client (including an SDK worker that already exited)
    // must never wait for a custom event that cannot be serviced.
    mqtt = HaMqtt::create(config);
    const int before = fake_mqtt_custom_calls;
    mqtt.reset();
    assert(fake_mqtt_custom_calls == before);

    // Partial factory failures destroy their handle without stopping a worker
    // that never started, and without waiting on shutdown semaphores.
    const int stopped = fake_mqtt_stops;
    fake_mqtt_start_result = ESP_FAIL;
    assert(!HaMqtt::create(config));
    fake_mqtt_start_result = ESP_OK;
    fake_mqtt_register_result = ESP_FAIL;
    assert(!HaMqtt::create(config));
    fake_mqtt_register_result = ESP_OK;
    assert(fake_mqtt_stops == stopped && fake_mqtt_custom_calls == before);
    puts("MQTT teardown/LWT scenarios passed");
}
