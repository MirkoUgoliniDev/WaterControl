#include "../../components/provisioning/input_validation.hpp"
#include <cassert>
#include <cstring>
#include <limits>
#include <cstdio>
#include <initializer_list>
#include <string>
using namespace watercontrol::provisioning_input;
int main() {
    for (const char* good : {"mqtt://broker", "mqtt://192.168.1.10:1883", "mqtt://home-assistant.local/", "mqtt://[::1]:1883", "mqtt://[2001:db8::1]", "mqtt://[::ffff:192.168.1.2]"})
        assert(mqtt_uri(good, 64));
    for (const char* bad : {"mqtts://broker", "ws://broker", "wss://broker", "http://broker", "mqtt://", "mqtt://broker:", "mqtt://broker:0", "mqtt://broker:65536", "mqtt://broker:999999999999", "mqtt://-broker", "mqtt://broker..local", "mqtt://broker/path", "mqtt://broker?x", "mqtt://u@broker", "mqtt://[::::]", "mqtt://[::ffff:192.168.001.1]", "mqtt://[1:2:3]", "mqtt://[1:2:3:4:5:6:7:8::]", "mqtt://[::ffff:256.1.1.1]", "mqtt://broker name"})
        assert(!mqtt_uri(bad, 64));
    assert(!mqtt_uri("mqtt://[::1]",64,false));
    assert(!mqtt_uri("mqtt://broker",13));
    assert(same_origin("http://watercontrol.local", "WaterControl.local:80"));
    for(const char* origin : {"null", "https://watercontrol.local", "http://watercontrol.local.evil", "http://watercontrol.local/", "http://watercontrol.local:81"})
        assert(!same_origin(origin,"watercontrol.local"));
    uint32_t number = 9;
    assert(unsigned_number("247", 1, 247, number) && number == 247);
    for (const char* bad : {"-1", "+1", "12abc", "4294967296", "184467440737095516160", "", " 1"})
        assert(!unsigned_number(bad, 0, UINT32_MAX, number));
    assert(!unsigned_number("248", 1, 247, number));
    float value = 0;
    assert(real_number("0.05", 0, 1000, value) && value > 0);
    for (const char* bad : {"nan", "inf", "1e1000", "-0.1", "1suffix", ""})
        assert(!real_number(bad, 0, 1000, value));
    char out[128];
    assert(escape("'<&\"", out, sizeof(out), false));
    assert(std::strcmp(out, "&#39;&lt;&amp;&quot;") == 0);
    assert(escape("\"\\\n", out, sizeof(out), true));
    assert(std::strcmp(out, "\\\"\\\\\\u000a") == 0);
    char too_small[6];
    assert(!escape("\"", too_small, sizeof(too_small), false));
    assert(too_small[0] == 0);
    assert(escape("", too_small, 1, true));
    assert(!escape("x", too_small, 1, true));
    assert(valid_form_body("ssid=casa%26giardino&wpass=a%27b%22c"));
    assert(form_field("ssid=casa%26giardino", "ssid", out, sizeof(out)));
    assert(std::strcmp(out, "casa&giardino") == 0);
    for (const char* bad : {"ssid=a%00b", "wpass=secret%", "maddr=%1g", "lmin=12%0a", "badfield"})
        assert(!valid_form_body(bad));
    assert(!valid_form_body("ssid=123456789012345678901234567890123"));
    for (const char* bad : {"devid=abc", "devid=", "devid=abc%00invalid", "de%76id=abc",
                           "dname=a&dname=b", "dname=bad%00name"})
        assert(!valid_form_body(bad));
    assert(valid_form_body("dname=Acqua+citt%C3%A0"));
    assert(form_field("dname=Acqua+citt%C3%A0", "dname", out, sizeof(out)));
    assert(std::strcmp(out, "Acqua città") == 0);
    assert(valid_form_body(("dname=" + std::string(47, 'a')).c_str()));
    assert(!valid_form_body(("dname=" + std::string(48, 'a')).c_str()));
    std::string unicode_name = "dname=";
    for (int i = 0; i < 23; ++i) unicode_name += "%C3%A0";
    assert(valid_form_body((unicode_name + "a").c_str())); // 47 decoded bytes
    assert(!valid_form_body((unicode_name + "%C3%A0").c_str())); // 48 bytes
    assert(credentials_match(reinterpret_cast<const unsigned char*>("admin:password"), 14, "password"));
    assert(!credentials_match(reinterpret_cast<const unsigned char*>("admin:password"), 13, "password"));
    assert(!credentials_match(reinterpret_cast<const unsigned char*>("wrong:password"), 14, "password"));
    assert(!credentials_match(reinterpret_cast<const unsigned char*>("admin:passwore"), 14, "password"));
    assert(!credentials_match(reinterpret_cast<const unsigned char*>("admin:"), 6, ""));
    std::puts("PASS: bounded provisioning numeric parsing and HTML/JSON escaping");
}
