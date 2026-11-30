#include "fake.hpp"
#include <cassert>
#include <fstream>
#define private public
#include "../../components/ha_mqtt/ha_mqtt.hpp"
#undef private
#include "../../components/ha_mqtt/ha_mqtt.cpp"
using namespace watercontrol;

int main()
{
    std::ofstream output("mqtt-identity-capture.jsonl", std::ios::binary);
    assert(output.good());
    const char* ids[] = {"watercontrol_aabbcc000001", "watercontrol_aabbcc000002",
                         "watercontrol_aabbcc000003"};
    const auto capture = [&](const char* scenario, const char* id, const char* name) {
        HaMqttConfig config;
        std::snprintf(config.device_id, sizeof(config.device_id), "%s", id);
        std::snprintf(config.device_name, sizeof(config.device_name), "%s", name);
        auto mqtt = HaMqtt::create(config);
        assert(mqtt);
        mqtt->on_connected();
        published.clear();
        assert(mqtt->take_snapshot_request());
        size_t count = 0;
        for (const auto& message : published) {
            if (message.topic.ends_with("/config") && !message.payload.empty()) {
                output << "{\"case\":\"" << scenario << "\",\"topic\":\""
                       << message.topic << "\",\"payload\":" << message.payload << "}\n";
                ++count;
            }
        }
        assert(count == 31);

        // Same friendly names must never route another valve's OPEN command
        // to this instance: only its immutable ID is a command namespace.
        int opens = 0;
        mqtt->set_command_callback([](HaCommand command, const HaCommandArgs&, void* ctx) {
            assert(command == HaCommand::ValveOpen);
            ++*static_cast<int*>(ctx);
        }, &opens);
        for (const char* destination : ids) {
            std::string topic = std::string("watercontrol/") + destination + "/valve/set";
            char payload[] = "OPEN";
            esp_mqtt_event_t event{};
            event.topic = topic.data(); event.topic_len = static_cast<int>(topic.size());
            event.data = payload; event.data_len = event.total_data_len = 4;
            mqtt->on_data(event);
        }
        assert(opens == 1);
    };
    capture("before", ids[0], "Acqua cucina");
    capture("after", ids[0], "Acqua \"città\"\\piano ☔");
    capture("same-a", ids[0], "Acqua condivisa");
    capture("same-b", ids[1], "Acqua condivisa");
    capture("same-c", ids[2], "Acqua condivisa");
    output.close();
    assert(output.good());
    puts("MQTT identity captures and cross-device command isolation passed");
}
