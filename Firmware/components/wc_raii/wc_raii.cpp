#include "wc_raii.hpp"

#include "esp_log.h"
#include <cstdlib>
#include <climits>

namespace watercontrol {
namespace raii {

namespace {
const char* TAG = "wc_raii";
}

esp_err_t GpioOut::configure(gpio_num_t pin, bool active_high)
{
    if (configured_) return ESP_ERR_INVALID_STATE;
    if (!GPIO_IS_VALID_OUTPUT_GPIO(pin)) {
        return ESP_ERR_INVALID_ARG;
    }

    pin_ = pin;
    active_high_ = active_high;

    gpio_config_t io{};
    io.pin_bit_mask = 1ULL << static_cast<uint32_t>(pin);
    io.mode = GPIO_MODE_OUTPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;

    // Livello di riposo prima di abilitare l'uscita, cosi' il rele' non riceve
    // mai un impulso spurio durante la configurazione.
    esp_err_t err = gpio_set_level(pin, inactive_level());
    if (err != ESP_OK) {
        return err;
    }

    err = gpio_config(&io);
    if (err != ESP_OK) {
        return err;
    }

    // The output is now live, so the destructor owns its safe level even if
    // the final driver write fails.
    configured_ = true;
    err = gpio_set_level(pin, inactive_level());
    if (err != ESP_OK) {
        return err;
    }
    return ESP_OK;
}

esp_err_t GpioIn::configure(gpio_num_t pin, bool active_high)
{
    if (configured_) return ESP_ERR_INVALID_STATE;
    if (!GPIO_IS_VALID_GPIO(pin)) {
        return ESP_ERR_INVALID_ARG;
    }

    pin_ = pin;
    active_high_ = active_high;

    gpio_config_t io{};
    io.pin_bit_mask = 1ULL << static_cast<uint32_t>(pin);
    io.mode = GPIO_MODE_INPUT;
    // Il pull interno tiene il pin al livello non attivo quando il
    // fototransistor dell'optoisolatore e' interdetto.
    io.pull_up_en = active_high ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE;
    io.pull_down_en = active_high ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;

    const esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        return err;
    }

    configured_ = true;
    return ESP_OK;
}

UartPort::~UartPort()
{
    if (installed_) {
        uart_driver_delete(port_);
        installed_ = false;
    }
}

esp_err_t UartPort::configure(uart_port_t port, gpio_num_t tx, gpio_num_t rx, gpio_num_t de_re,
                              uint32_t baud, uart_parity_t parity, size_t rx_buffer)
{
    if (installed_) return ESP_ERR_INVALID_STATE;
    if (baud == 0 || baud > INT_MAX || rx_buffer > INT_MAX) return ESP_ERR_INVALID_ARG;
    uart_config_t uart_cfg{};
    uart_cfg.baud_rate = static_cast<int>(baud);
    uart_cfg.data_bits = UART_DATA_8_BITS;
    uart_cfg.parity = parity;
    uart_cfg.stop_bits = UART_STOP_BITS_1;
    uart_cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    uart_cfg.source_clk = UART_SCLK_DEFAULT;

    esp_err_t err = uart_driver_install(port, static_cast<int>(rx_buffer), 0, 0, nullptr, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install(%d) fallita: %s", static_cast<int>(port),
                 esp_err_to_name(err));
        return err;
    }

    // Da qui in poi il driver e' installato: registrandolo subito, un'uscita
    // anticipata per errore viene comunque ripulita dal distruttore.
    port_ = port;
    installed_ = true;
    const auto rollback = [this](esp_err_t failure) {
        uart_driver_delete(port_);
        installed_ = false;
        port_ = UART_NUM_MAX;
        return failure;
    };

    err = uart_param_config(port, &uart_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config fallita: %s", esp_err_to_name(err));
        return rollback(err);
    }

    err = uart_set_pin(port, tx, rx, de_re, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin fallita: %s", esp_err_to_name(err));
        return rollback(err);
    }

    if (de_re != GPIO_NUM_NC) {
        // Il DE/RE viene pilotato dall'hardware come RTS.
        err = uart_set_mode(port, UART_MODE_RS485_HALF_DUPLEX);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "uart_set_mode(RS485) fallita: %s", esp_err_to_name(err));
            return rollback(err);
        }
    }

    ESP_LOGI(TAG, "UART%d pronta: tx=%d rx=%d de/re=%d %lu baud parity=%d",
             static_cast<int>(port), static_cast<int>(tx), static_cast<int>(rx),
             static_cast<int>(de_re), static_cast<unsigned long>(baud),
             static_cast<int>(parity));
    return ESP_OK;
}

esp_err_t UartPort::flush_input() const
{
    return installed_ ? uart_flush_input(port_) : ESP_ERR_INVALID_STATE;
}

int UartPort::write(const uint8_t* data, size_t len) const
{
    if (!installed_) {
        return -1;
    }
    return uart_write_bytes(port_, reinterpret_cast<const char*>(data), len);
}

int UartPort::read(uint8_t* data, size_t len, TickType_t timeout) const
{
    if (!installed_) {
        return -1;
    }
    return uart_read_bytes(port_, data, static_cast<uint32_t>(len), timeout);
}

esp_err_t UartPort::wait_tx_done(TickType_t timeout) const
{
    return installed_ ? uart_wait_tx_done(port_, timeout) : ESP_ERR_INVALID_STATE;
}

void task_exit_park()
{
    // Il task si sospende invece di autocancellarsi: da qui in poi non tocca
    // piu' nessuna struttura del kernel legata all'oggetto, e il proprietario
    // puo' cancellarlo e distruggere i membri in sicurezza. Il ciclo copre la
    // ripresa spuria, che non deve mai far tornare il controllo al chiamante.
    while (true) {
        vTaskSuspend(nullptr);
    }
}

bool task_join(TaskHandle_t& task, const BinarySemaphore& exited, TickType_t timeout)
{
    if (task == nullptr) {
        return true;
    }

    // Destroying a task owner from its own callback cannot be made safe by
    // returning false: its destructor would free the running task's context.
    if (task == xTaskGetCurrentTaskHandle()) {
        ESP_LOGE(TAG, "self-join non consentito: distruggere il proprietario da un altro task");
        std::abort();
    }
    const TickType_t started = xTaskGetTickCount();
    if (!exited.take(timeout)) {
        ESP_LOGE(TAG, "join fallito: il task non ha segnalato l'uscita");
        return false;
    }

    // La give() dice "sto uscendo", non "sono uscito": l'attesa vera e' che il
    // task raggiunga eSuspended, cioe' che abbia completato task_exit_park().
    while (true) {
        if (eTaskGetState(task) == eSuspended) {
            vTaskDelete(task);
            task = nullptr;
            return true;
        }
        if (timeout != portMAX_DELAY && xTaskGetTickCount() - started >= timeout) {
            // Preserve the rendezvous for a later retry after a finite timeout.
            exited.give();
            ESP_LOGE(TAG, "join scaduto: il proprietario deve restare vivo");
            return false;
        }
        // 2 ms rounds down to zero at CONFIG_FREERTOS_HZ=100: yielding alone
        // can starve the lower-priority exiting task forever on one core.
        vTaskDelay(pdMS_TO_TICKS(2) > 0 ? pdMS_TO_TICKS(2) : 1);
    }
}

}  // namespace raii
}  // namespace watercontrol
