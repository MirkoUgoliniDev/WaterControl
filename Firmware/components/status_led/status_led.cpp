#include "status_led.hpp"

#include <new>

#include "esp_log.h"
#include "led_strip.h"

namespace watercontrol {

namespace {

const char* TAG = "status_led";

// Un pattern e' una sequenza di durate in ms: si parte acceso e si alterna a
// ogni elemento. La sequenza si ripete finche' il pattern non cambia.
struct PatternDef {
    const uint16_t* steps;
    uint8_t count;
};

// --- RITMI ---
// Una sequenza di durate in ms: si parte acceso e si alterna a ogni elemento.
// Un passo di durata nulla chiude la sequenza (vedi task_main: viene saltato
// senza essere renderizzato), quindi {1000, 0} vale "fisso acceso".
const uint16_t kBoot[] = {1000, 0};                       // fisso
const uint16_t kProvisioning[] = {120, 120};              // veloce
const uint16_t kConnecting[] = {100, 100, 100, 700};      // doppio lampeggio
const uint16_t kOffline[] = {60, 2940};                   // battito breve
const uint16_t kUpdating[] = {400, 400};                  // lento regolare
const uint16_t kOk[] = {60, 2940};                        // battito breve
const uint16_t kValveMoving[] = {80, 80};                 // rapido
const uint16_t kMeterLost[] = {150, 2850};                // battito lungo
const uint16_t kAlarm[] = {150, 150, 150, 150, 150, 900}; // tre impulsi
const uint16_t kFault[] = {900, 100};                     // quasi fisso
const uint16_t kOff[] = {0, 1000};

// --- COLORI ---
// Quattro soli colori, uno per famiglia. Sono primari (piu' il bianco) perche'
// a luminosita' ridotta le tinte miste -- ambra, ciano, magenta -- diventano
// indistinguibili fra loro, mentre questi restano leggibili.
constexpr LedColor kWhite{255, 255, 255};
constexpr LedColor kBlue {  0,  80, 255};
constexpr LedColor kGreen{  0, 255,   0};
constexpr LedColor kRed  {255,   0,   0};

LedColor pattern_color(LedPattern pattern)
{
    switch (pattern) {
        case LedPattern::Boot:         return kWhite;
        case LedPattern::Provisioning:
        case LedPattern::Connecting:
        case LedPattern::Offline:
        case LedPattern::Updating:     return kBlue;
        case LedPattern::Ok:
        case LedPattern::ValveMoving:  return kGreen;
        case LedPattern::MeterLost:
        case LedPattern::Alarm:
        case LedPattern::Fault:        return kRed;
        case LedPattern::Off:          break;
    }
    return LedColor{};
}

// Famiglia rossa: la sola che chiede un intervento, e la sola a piena scala.
bool is_alert(LedPattern pattern)
{
    return pattern == LedPattern::MeterLost || pattern == LedPattern::Alarm ||
           pattern == LedPattern::Fault;
}

PatternDef pattern_def(LedPattern pattern)
{
    switch (pattern) {
        case LedPattern::Boot:         return {kBoot, 2};
        case LedPattern::Provisioning: return {kProvisioning, 2};
        case LedPattern::Connecting:   return {kConnecting, 4};
        case LedPattern::Offline:      return {kOffline, 2};
        case LedPattern::Updating:     return {kUpdating, 2};
        case LedPattern::Ok:           return {kOk, 2};
        case LedPattern::ValveMoving:  return {kValveMoving, 2};
        case LedPattern::MeterLost:    return {kMeterLost, 2};
        case LedPattern::Alarm:        return {kAlarm, 6};
        case LedPattern::Fault:        return {kFault, 2};
        case LedPattern::Off:          break;
    }
    return {kOff, 2};
}

}  // namespace

LedStripDevice::~LedStripDevice()
{
    if (handle_ == nullptr) return;
    // Spegnere PRIMA di liberare: led_strip_del() rilascia il canale RMT senza
    // toccare il LED, che resterebbe acceso con l'ultimo colore trasmesso.
    led_strip_clear(handle_);
    led_strip_del(handle_);
    handle_ = nullptr;
}

esp_err_t LedStripDevice::configure(gpio_num_t gpio)
{
    if (handle_ != nullptr) return ESP_ERR_INVALID_STATE;

    // Campi assegnati uno a uno invece che con initializer designati: la
    // disposizione delle struct del componente cambia fra versioni, e cosi' un
    // aggiornamento della dipendenza non puo' spostare silenziosamente un valore
    // nel campo sbagliato.
    led_strip_config_t strip_cfg = {};
    strip_cfg.strip_gpio_num = static_cast<int>(gpio);
    strip_cfg.max_leds = 1;
    strip_cfg.led_model = LED_MODEL_WS2812;
    strip_cfg.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;
    strip_cfg.flags.invert_out = false;

    led_strip_rmt_config_t rmt_cfg = {};
    rmt_cfg.clk_src = RMT_CLK_SRC_DEFAULT;
    rmt_cfg.resolution_hz = 10 * 1000 * 1000;  // 10 MHz: 0,1 us per tick
    rmt_cfg.mem_block_symbols = 0;             // default del driver
    rmt_cfg.flags.with_dma = false;            // un solo LED: il DMA non serve

    const esp_err_t err = led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &handle_);
    if (err != ESP_OK) {
        handle_ = nullptr;
        return err;
    }
    return led_strip_clear(handle_);
}

esp_err_t LedStripDevice::show(const LedColor& color)
{
    if (handle_ == nullptr) return ESP_ERR_INVALID_STATE;
    const esp_err_t err = led_strip_set_pixel(handle_, 0, color.r, color.g, color.b);
    if (err != ESP_OK) return err;
    return led_strip_refresh(handle_);
}

void LedStripDevice::off()
{
    if (handle_ != nullptr) led_strip_clear(handle_);
}

const char* to_string(LedPattern pattern)
{
    switch (pattern) {
        case LedPattern::Off:          return "off";
        case LedPattern::Boot:         return "boot";
        case LedPattern::Provisioning: return "provisioning";
        case LedPattern::Connecting:   return "connecting";
        case LedPattern::Offline:      return "offline";
        case LedPattern::Updating:     return "updating";
        case LedPattern::Ok:           return "ok";
        case LedPattern::ValveMoving:  return "valve_moving";
        case LedPattern::MeterLost:    return "meter_lost";
        case LedPattern::Alarm:        return "alarm";
        case LedPattern::Fault:        return "fault";
    }
    return "invalid";
}

std::unique_ptr<StatusLed> StatusLed::create(const StatusLedConfig& config)
{
    if (config.task_stack < 2048 || config.task_priority >= configMAX_PRIORITIES) {
        ESP_LOGE(TAG, "stack/priorita' task non validi");
        return nullptr;
    }
    if (!GPIO_IS_VALID_OUTPUT_GPIO(config.gpio)) {
        ESP_LOGE(TAG, "GPIO %d non valido come uscita", static_cast<int>(config.gpio));
        return nullptr;
    }

    std::unique_ptr<StatusLed> led(new (std::nothrow) StatusLed());
    if (!led) return nullptr;
    if (led->init(config) != ESP_OK) {
        return nullptr;
    }
    return led;
}

esp_err_t StatusLed::init(const StatusLedConfig& config)
{
    cfg_ = config;

    if (!mutex_.valid() || !task_exited_.valid()) {
        return ESP_ERR_NO_MEM;
    }

    const esp_err_t err = strip_.configure(cfg_.gpio);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "WS2812 su GPIO %d non inizializzato: %s", static_cast<int>(cfg_.gpio),
                 esp_err_to_name(err));
        return err;
    }

    running_ = true;
    if (xTaskCreate(&StatusLed::task_trampoline, "status_led", cfg_.task_stack, this,
                    cfg_.task_priority, &task_) != pdPASS) {
        running_ = false;
        task_ = nullptr;
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "LED RGB di stato su GPIO %d (luminosita' %u/255, allarmi %u/255)",
             static_cast<int>(cfg_.gpio), static_cast<unsigned>(cfg_.brightness),
             static_cast<unsigned>(cfg_.brightness_alert));
    return ESP_OK;
}

StatusLed::~StatusLed()
{
    TaskHandle_t task = nullptr;
    if (mutex_.valid()) {
        raii::Lock lock(mutex_);
        running_ = false;
        task = task_;
        task_ = nullptr;
    }
    if (task != nullptr) {
        xTaskNotifyGive(task);
        raii::task_join(task, task_exited_);
    }
    // Il LED si spegne qui, a task fermo: ~LedStripDevice lo rifarebbe comunque,
    // ma l'ordine esplicito e' quello che conta per una segnalazione di stato.
    strip_.off();
}

void StatusLed::render(LedPattern pattern, bool on)
{
    if (!on) {
        strip_.off();
        return;
    }
    const LedColor full = pattern_color(pattern);
    const uint16_t scale = is_alert(pattern) ? cfg_.brightness_alert : cfg_.brightness;
    const LedColor scaled{
        static_cast<uint8_t>(full.r * scale / 255),
        static_cast<uint8_t>(full.g * scale / 255),
        static_cast<uint8_t>(full.b * scale / 255),
    };
    strip_.show(scaled);
}

void StatusLed::task_trampoline(void* arg)
{
    static_cast<StatusLed*>(arg)->task_main();
}

void StatusLed::task_main()
{
    LedPattern current = LedPattern::Boot;
    PatternDef def = pattern_def(current);
    uint8_t step = 0;

    while (running_) {
        LedPattern wanted;
        {
            raii::Lock lock(mutex_);
            wanted = pattern_;
        }

        if (wanted != current) {
            current = wanted;
            def = pattern_def(current);
            step = 0;
        }

        const bool on = (step % 2) == 0;
        const uint16_t duration = def.steps[step];
        step = static_cast<uint8_t>((step + 1) % def.count);

        if (duration == 0) {
            // Passo a durata nulla: si salta SENZA renderizzarlo. Accendendo il
            // LED prima di questo controllo, kBoot {1000,0} lo spegneva per 50 ms
            // a ogni ciclo e kOff {0,1000} lo accendeva per 50 ms: i due pattern
            // "fisso acceso" e "spento" erano gli unici a lampeggiare.
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        render(current, on);

        // Attesa interrompibile: un cambio di pattern non aspetta la fine del
        // passo corrente piu' di 100 ms.
        uint16_t remaining = duration;
        while (remaining > 0 && running_) {
            const uint16_t slice = remaining > 100 ? 100 : remaining;
            vTaskDelay(pdMS_TO_TICKS(slice));
            remaining = static_cast<uint16_t>(remaining - slice);

            raii::Lock lock(mutex_);
            if (pattern_ != current) {
                break;
            }
        }
    }

    strip_.off();
    task_exited_.give();
    raii::task_exit_park();
}

void StatusLed::set(LedPattern pattern)
{
    raii::Lock lock(mutex_);
    if (pattern_ != pattern) {
        pattern_ = pattern;
        ESP_LOGD(TAG, "pattern -> %s", to_string(pattern));
    }
}

LedPattern StatusLed::pattern() const
{
    raii::Lock lock(mutex_);
    return pattern_;
}

}  // namespace watercontrol
