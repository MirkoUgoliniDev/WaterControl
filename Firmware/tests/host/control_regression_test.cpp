#include "fake.hpp"
#include <cassert>
#include <limits>
#define private public
#include "../../components/meter_panda/meter_panda.hpp"
#include "../../components/leak_guard/leak_guard.hpp"
#undef private
#include "../../components/meter_panda/meter_panda.cpp"
#include "../../main/control_config.hpp"
// Separate translation units avoid anonymous namespace TAG collisions.

using namespace watercontrol;
using namespace watercontrol::raii;

static MeterReading reading(int64_t seconds, float flow, float total)
{
    MeterReading r;
    r.valid = true; r.timestamp_us = seconds * 1000000;
    r.flow_m3h = flow; r.total_m3 = total;
    return r;
}

static void leak_cases()
{
    LeakGuardConfig cfg;
    cfg.volume_limit_m3 = 0.5f;
    cfg.continuous_minutes = 1;
    LeakGuard guard(cfg);
    guard.update(reading(1, 1, 0));
    guard.update(reading(2, 1, 1));
    assert(guard.alarm_latched());
    const auto sequence = guard.alarm_seq_;
    guard.set_enabled(false);
    guard.set_enabled(false); // second disable must not acknowledge
    guard.update(reading(3, 0, 1)); // neither may a valid disabled sample
    assert(guard.alarm_latched() && guard.reason() == LeakReason::VolumeLimit);
    cfg.enabled = false; guard.set_config(cfg);
    assert(guard.alarm_latched());
    cfg.enabled = true; guard.set_config(cfg);
    assert(guard.state() == LeakState::Alarm && guard.alarm_pending(sequence));
    guard.update(reading(4, 1, 100));
    assert(guard.alarm_seq_ == sequence); // no duplicate callback/allarm
    guard.acknowledge();
    assert(!guard.alarm_latched());

    cfg.flow_threshold_m3h = 0;
    LeakGuard zero(cfg);
    zero.update(reading(0, 0, 0)); zero.update(reading(61, 0, 0));
    assert(zero.state() == LeakState::Idle);
    zero.update(reading(62, 1, 0)); zero.update(reading(1, 1, 0));
    assert(zero.state() == LeakState::Flowing && zero.episode_seconds() == 0);
    zero.update(reading(63, 1, 0)); assert(zero.episode_seconds() == 1);

    cfg.meter_silence_s = 10;
    LeakGuard silent(cfg);
    silent.tick(0); silent.tick(10000000);
    assert(silent.state() == LeakState::Alarm); // zero is a real first timestamp
    fake_ticks = 100000;
    silent.acknowledge(); // long after the alert: restart grace now
    silent.tick(100000000); assert(silent.state() == LeakState::Idle);
    silent.tick(109000000); assert(silent.state() == LeakState::Idle);
    silent.tick(110000000); assert(silent.state() == LeakState::Alarm);

    // Allarme ripristinato dopo un reset: agganciato senza callback finche' non
    // viene riconosciuto, anche con la sorveglianza spenta.
    LeakGuardConfig restored_cfg;
    LeakGuard restored(restored_cfg);
    int callbacks = 0;
    restored.set_callback([](const LeakEvent&, void* c) { ++*static_cast<int*>(c); }, &callbacks);
    restored.restore_alarm(LeakReason::MeterSilent);  // diagnostico: non si ripristina
    assert(!restored.alarm_latched());
    restored.restore_alarm(LeakReason::VolumeLimit);
    assert(restored.alarm_latched() && restored.state() == LeakState::Alarm &&
           restored.reason() == LeakReason::VolumeLimit && callbacks == 0);
    restored.update(reading(1, 0, 10));
    assert(restored.alarm_latched());  // nessun campione lo cancella
    restored.acknowledge();
    assert(!restored.alarm_latched() && restored.state() == LeakState::Idle);
    restored_cfg.enabled = false;
    LeakGuard restored_off(restored_cfg);
    restored_off.restore_alarm(LeakReason::ContinuousFlow);
    assert(restored_off.alarm_latched() && restored_off.state() == LeakState::Disabled);
}

static void silence_recovery_cases()
{
    for (bool volume : {false, true}) {
      for (bool tick_during_gap : {false, true}) {
        LeakGuardConfig cfg;
        cfg.auto_close = true;
        cfg.meter_silence_s = 10;
        cfg.continuous_minutes = volume ? 0 : 1;
        cfg.volume_limit_m3 = volume ? 0.5f : 0;
        LeakGuard guard(cfg);
        std::vector<LeakEvent> events;
        guard.set_callback([](const LeakEvent& e, void* ctx) {
            static_cast<std::vector<LeakEvent>*>(ctx)->push_back(e);
        }, &events);
        guard.update(reading(1, 10, 0));
        guard.tick(11000000);
        assert(events.size() == 1 && !events[0].auto_close_requested);
        const auto diagnostic_seq = events[0].seq;
        guard.update(reading(100, 0, 1));
        assert(guard.state() == LeakState::Alarm && guard.alarm_pending(diagnostic_seq));
        guard.update(reading(101, 10, 1));
        guard.update(reading(106, 10, 1.1f));
        // A second outage must discard the partial episode, with no duplicate
        // MeterSilent and no inclusion of the unobserved time/volume.
        if (tick_during_gap) guard.tick(116000000);
        guard.update(reading(200, 10, 10));
        assert(events.size() == 1 && guard.episode_seconds() == 0);
        assert(guard.episode_volume_m3() == 0);
        for (int s = 201; s <= 260; ++s) {
            guard.update(reading(s, 10, 10 + (volume ? (s - 200) * 0.01f : 0)));
        }
        assert(events.size() == 2 && events[1].auto_close_requested);
        assert(events[1].reason == (volume ? LeakReason::VolumeLimit : LeakReason::ContinuousFlow));
        assert(events[1].seq != diagnostic_seq && !guard.alarm_pending(diagnostic_seq));
        guard.update(reading(1000, 10, 100));
        assert(events.size() == 2 && guard.alarm_latched());
      }
    }
}

// Toggling auto-close at runtime (Home Assistant switch): the episode in
// progress is preserved, the new value applies to the next alarm only and a
// latched alarm produces no extra event.
static void auto_close_toggle_cases()
{
    LeakGuardConfig cfg;
    cfg.continuous_minutes = 0;
    cfg.volume_limit_m3 = 0.5f;
    LeakGuard guard(cfg);
    std::vector<LeakEvent> events;
    guard.set_callback([](const LeakEvent& e, void* ctx) {
        static_cast<std::vector<LeakEvent>*>(ctx)->push_back(e);
    }, &events);
    guard.update(reading(1, 1, 0));
    guard.update(reading(2, 1, 0.3f));
    guard.set_auto_close(true);
    assert(guard.snapshot().auto_close && guard.episode_volume_m3() > 0.29f);
    guard.update(reading(3, 1, 0.6f));
    assert(events.size() == 1 && events[0].auto_close_requested);
    guard.set_auto_close(false);
    guard.set_auto_close(true);
    assert(events.size() == 1 && guard.alarm_latched());
    guard.acknowledge();
    guard.set_auto_close(false);
    guard.update(reading(10, 1, 1.0f));
    guard.update(reading(11, 1, 1.6f));
    assert(events.size() == 2 && !events[1].auto_close_requested && !guard.snapshot().auto_close);
}

static void meter_cases()
{
    MeterConfig cfg;
    cfg.tx_gpio = 17; cfg.rx_gpio = 18;
    assert(cfg.validate() == ESP_OK);
    cfg.task_priority = configMAX_PRIORITIES;
    assert(cfg.validate() == ESP_ERR_INVALID_ARG); cfg.task_priority = 4;
    cfg.rx_gpio = 17; assert(cfg.validate() == ESP_ERR_INVALID_ARG);
    cfg.rx_gpio = 18; cfg.de_re_gpio = 18; assert(cfg.validate() == ESP_ERR_INVALID_ARG);
    cfg.de_re_gpio = GPIO_NUM_NC;
    cfg.retries = 255; cfg.response_timeout_ms = UINT32_MAX;
    cfg.sanitize();
    assert(cfg.retries == 5 && cfg.response_timeout_ms == 5000);
    auto meter = PandaMeter::create(cfg); assert(meter);

    // Valid all-zero register frame, complete already when TX finishes.
    uart_reply.assign(3 + 52, 0); uart_reply[0] = 1; uart_reply[1] = 3; uart_reply[2] = 52;
    auto crc = modbus_crc16(uart_reply.data(), uart_reply.size());
    uart_reply.push_back(static_cast<uint8_t>(crc)); uart_reply.push_back(crc >> 8);
    MeterReading out;
    uart_echo = false;
    assert(meter->poll_once(out) == ESP_OK && out.valid && uart_response.empty());
    uart_echo = true;
    assert(meter->poll_once(out) == ESP_OK && out.valid && uart_response.empty());
    assert(meter->success_count() == 2);

    // Frame d'esempio del manuale Panda, CRC compreso (docs/Contatore/panda_rs485.txt).
    const uint16_t manual[PandaMeter::kRegisterCount] = {
        0x3F7D, 0x40D9, 0x0FC5, 0x420F, 0x851F, 0x4145, 0xB438, 0x4996, 0x0000, 0x4000,
        0x851F, 0x4145, 0xFEF4, 0x3E94, 0xE148, 0x41E4, 0, 0, 0, 0, 0, 0, 0,
        0x4128, 0x2409, 0x1901};
    auto frame_of = [](const uint16_t* regs) {
        std::vector<uint8_t> f = {1, 3, 52};
        for (unsigned i = 0; i < PandaMeter::kRegisterCount; ++i) {
            f.push_back(static_cast<uint8_t>(regs[i] >> 8)); f.push_back(static_cast<uint8_t>(regs[i]));
        }
        const auto c = modbus_crc16(f.data(), f.size());
        f.push_back(static_cast<uint8_t>(c)); f.push_back(static_cast<uint8_t>(c >> 8));
        return f;
    };
    uart_echo = false;
    uart_reply = frame_of(manual);
    assert(uart_reply[uart_reply.size() - 2] == 0x4C && uart_reply.back() == 0x2B);
    assert(meter->poll_once(out) == ESP_OK);
    assert(std::fabs(out.flow_m3h - 6.789f) < 1e-4f && std::fabs(out.total_m3 - 35.7654f) < 1e-4f);
    assert(std::fabs(out.pressure_mpa - 0.291f) < 1e-4f && std::fabs(out.temperature_c - 28.61f) < 1e-4f);
    assert(out.status_code == 2); // float 2.0, non 0x40000000

    // Un byte spurio al cambio di direzione del bus non deve far perdere la risposta.
    for (const uint8_t junk : {uint8_t{0x00}, uint8_t{0xFF}}) {
        uart_reply = frame_of(manual);
        uart_reply.insert(uart_reply.begin(), junk);
        assert(meter->poll_once(out) == ESP_OK && out.status_code == 2);
    }

    // Contatore in formato intero (L, L/h): interi letti come float sono denormali.
    uint16_t integer[PandaMeter::kRegisterCount] = {};
    integer[0] = 6789; integer[2] = 35765;
    uart_reply = frame_of(integer);
    assert(meter->poll_once(out) == ESP_ERR_INVALID_RESPONSE && !out.valid);
    uart_reply = frame_of(manual);

    uart_timeout = true;
    const unsigned before = uart_writes;
    assert(meter->poll_once(out) == ESP_ERR_TIMEOUT && !out.valid);
    assert(uart_writes - before == 6); // retries=255 can never loop forever
    meter->running_ = false;
    assert(meter->poll_once(out) == ESP_ERR_INVALID_STATE && !out.valid);
}

static void meter_initial_callback_case()
{
    MeterConfig cfg;
    cfg.tx_gpio=17;cfg.rx_gpio=18;
    cfg.poll_ms=3600000; // losing the first sample would defer delivery an hour
    uart_timeout=false;uart_echo=false;
    uart_reply.assign(3+52,0);
    uart_reply[0]=1;uart_reply[1]=3;uart_reply[2]=52;
    const auto crc=modbus_crc16(uart_reply.data(),uart_reply.size());
    uart_reply.push_back(static_cast<uint8_t>(crc));uart_reply.push_back(crc>>8);
    struct Context { bool factory_returned=false; unsigned samples=0; } context;
    bool task_returned=false;
    fake_task_create_hook=[&](void(*entry)(void*),void* arg) {
        auto* owner=static_cast<PandaMeter*>(arg);
        // Run the production polling task before xTaskCreate/factory returns,
        // then cooperate at its first wait so teardown sees a parked worker.
        fake_wait=[owner]{owner->running_=false;};
        entry(arg);
        task_returned=true;
        fake_wait={};
    };
    auto meter=PandaMeter::create(cfg,[](const MeterReading& sample,void* arg) {
        auto& ctx=*static_cast<Context*>(arg);
        assert(!ctx.factory_returned && sample.valid);
        ++ctx.samples;
    },&context);
    context.factory_returned=true;
    fake_task_create_hook={};
    assert(meter && task_returned && context.samples==1);
    assert(meter->success_count()==1 && meter->last().valid);
    meter.reset(); // callback context is still alive while the owner joins
    assert(context.samples==1);
}

static void polling_silence_config_cases()
{
    assert(meter_silence_seconds(MeterConfig{}) == 371);
    for (const uint32_t poll_ms : {10000u, 300000u, 600000u, 3600000u}) {
        for (bool maximum_retries : {false, true}) {
            MeterConfig meter;
            meter.poll_ms = poll_ms;
            if (maximum_retries) {
                meter.retries = 5;
                meter.response_timeout_ms = 5000;
            }
            const uint32_t silence_s = meter_silence_seconds(meter);
            assert(silence_s >= 300 && silence_s <= 86400);
            const int64_t transaction_ms = (meter.retries + 1LL) * kMeterTimeoutWindows *
                meter.response_timeout_ms + meter.retries * 100LL;
            // Even a poll with all timeout budgets and 4 s of scheduling jitter
            // must remain inside the configured silence window.
            const int64_t interval_us = (poll_ms + transaction_ms + 4000) * 1000;
            assert(interval_us < silence_s * 1000000LL);
            for (bool volume : {false, true}) {
                LeakGuardConfig cfg;
                cfg.auto_close = true;
                cfg.meter_silence_s = silence_s;
                cfg.continuous_minutes = volume ? 0 : 60;
                cfg.volume_limit_m3 = volume ? 0.5f : 0;
                LeakGuard guard(cfg);
                std::vector<LeakEvent> events;
                guard.set_callback([](const LeakEvent& event, void* context) {
                    static_cast<std::vector<LeakEvent>*>(context)->push_back(event);
                }, &events);
                auto sample = reading(0, 1, 0);
                guard.tick(0);
                guard.update(sample);
                for (int i = 1; i <= 1000 && events.empty(); ++i) {
                    sample.timestamp_us = i * interval_us;
                    sample.total_m3 = i * 0.1f;
                    guard.tick(sample.timestamp_us - 1);
                    assert(events.empty());
                    guard.update(sample);
                }
                assert(events.size() == 1 && events[0].auto_close_requested);
                assert(events[0].reason == (volume ? LeakReason::VolumeLimit
                                                 : LeakReason::ContinuousFlow));
            }
            LeakGuardConfig cfg;
            cfg.meter_silence_s = silence_s;
            LeakGuard silent(cfg);
            silent.tick(0);
            silent.tick(silence_s * 1000000LL - 1);
            assert(!silent.alarm_latched());
            silent.tick(silence_s * 1000000LL);
            assert(silent.reason() == LeakReason::MeterSilent);
        }
    }
    MeterConfig invalid;
    invalid.poll_ms = UINT32_MAX;
    invalid.response_timeout_ms = UINT32_MAX;
    invalid.retries = UINT8_MAX;
    assert(meter_silence_seconds(invalid) == 5976);
}

int main()
{
    leak_cases(); silence_recovery_cases(); auto_close_toggle_cases(); meter_cases(); meter_initial_callback_case(); polling_silence_config_cases();
    puts("Control: polling/silence integration, recovery/escalation, alarm latch, UART echo and retries passed");
}
