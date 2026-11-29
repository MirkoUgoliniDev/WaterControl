#pragma once

// Wrapper RAII condivisi dai componenti WaterControl.
//
// Ogni classe possiede una risorsa hardware o di sistema e la rilascia nel
// distruttore. Le eccezioni C++ sono disabilitate di default in ESP-IDF, quindi
// l'acquisizione avviene in un configure() che ritorna esp_err_t: il rilascio
// resta garantito dal distruttore anche se l'inizializzazione fallisce a meta'.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <cstdlib>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace watercontrol {
namespace raii {

class Mutex {
public:
    Mutex() : handle_(xSemaphoreCreateMutex()) {}
    ~Mutex()
    {
        if (handle_ != nullptr) {
            vSemaphoreDelete(handle_);
        }
    }

    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    bool valid() const { return handle_ != nullptr; }

    // IDF allocates the kernel object in internal RAM, even when its owner is
    // in PSRAM. Factories must check valid(); OOM must never turn locking into
    // a silent no-op and expose unprotected shared state.
    void lock() const
    {
        if (handle_ == nullptr) std::abort();
        const BaseType_t taken = xSemaphoreTake(handle_, portMAX_DELAY);
        if (taken != pdTRUE) std::abort();
    }
    bool try_lock() const { return handle_ && xSemaphoreTake(handle_, 0) == pdTRUE; }
    void unlock() const
    {
        if (handle_ != nullptr) {
            xSemaphoreGive(handle_);
        }
    }

private:
    SemaphoreHandle_t handle_;
};

class Lock {
public:
    explicit Lock(const Mutex& mutex) : mutex_(mutex), owned_(true) { mutex_.lock(); }
    Lock(const Mutex& mutex, std::try_to_lock_t) : mutex_(mutex), owned_(mutex_.try_lock()) {}
    ~Lock() { if (owned_) mutex_.unlock(); }
    bool owns_lock() const { return owned_; }

    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

private:
    const Mutex& mutex_;
    bool owned_;
};

class BinarySemaphore {
public:
    BinarySemaphore() : handle_(xSemaphoreCreateBinary()) {}
    ~BinarySemaphore()
    {
        if (handle_ != nullptr) {
            vSemaphoreDelete(handle_);
        }
    }

    BinarySemaphore(const BinarySemaphore&) = delete;
    BinarySemaphore& operator=(const BinarySemaphore&) = delete;

    bool valid() const { return handle_ != nullptr; }
    void give() const
    {
        if (handle_ != nullptr) {
            xSemaphoreGive(handle_);
        }
    }
    bool take(TickType_t ticks) const
    {
        if (handle_ == nullptr) {
            return false;
        }
        return xSemaphoreTake(handle_, ticks) == pdTRUE;
    }

private:
    SemaphoreHandle_t handle_;
};

// Rendez-vous di uscita di un task posseduto da un oggetto.
//
// Il problema che risolvono. Il modo naturale di terminare -- il task fa
// `exited.give(); vTaskDelete(nullptr);` e il distruttore fa `exited.take()` --
// ha una finestra su SMP: la give() sblocca il proprietario su un core mentre il
// task uscente sta ancora eseguendo l'epilogo di xQueueGenericSend sull'altro
// (uscita dalla sezione critica, rilascio dello spinlock della coda). Se il
// distruttore arriva a distruggere i membri prima, vSemaphoreDelete libera la
// struttura che l'altro core sta ancora toccando: use-after-free su memoria di
// sistema. La finestra e' di poche istruzioni, ma e' allargata o ristretta da
// dettagli irrilevanti come la presenza di un ESP_LOGI nel distruttore.
//
// Uso:
//   task uscente:   exited.give(); raii::task_exit_park();   // non ritorna
//   proprietario:   raii::task_join(task_, task_exited_);
//
// task_join() attende la give(), poi attende che il task sia effettivamente
// sospeso -- cioe' uscito da qualunque struttura del kernel -- e solo allora lo
// cancella e azzera l'handle.
[[noreturn]] void task_exit_park();

// Ritorna false se il task non e' arrivato a parcheggiarsi entro il timeout: in
// quel caso l'handle NON viene azzerato e il task non viene cancellato, perche'
// cancellarlo mentre e' ancora dentro il kernel e' esattamente il problema che
// questa funzione evita.
bool task_join(TaskHandle_t& task, const BinarySemaphore& exited,
               TickType_t timeout = portMAX_DELAY);

// Uscita verso la bobina di un rele'.
//
// NOTA DI SICUREZZA: il distruttore porta il pin al livello NON attivo ma non
// chiama gpio_reset_pin(), perche' il reset riabilita il pull-up interno e su un
// driver a logica attiva-bassa questo ecciterebbe il rele' proprio mentre
// l'oggetto viene distrutto. Meglio lasciare il pin come uscita pilotata a
// riposo.
class GpioOut {
public:
    GpioOut() = default;
    ~GpioOut()
    {
        if (configured_) {
            gpio_set_level(pin_, inactive_level());
        }
    }

    GpioOut(const GpioOut&) = delete;
    GpioOut& operator=(const GpioOut&) = delete;

    esp_err_t configure(gpio_num_t pin, bool active_high);

    void set(bool active) const
    {
        if (configured_) {
            gpio_set_level(pin_, active ? active_level() : inactive_level());
        }
    }

    bool configured() const { return configured_; }
    gpio_num_t pin() const { return pin_; }

private:
    uint32_t active_level() const { return active_high_ ? 1u : 0u; }
    uint32_t inactive_level() const { return active_high_ ? 0u : 1u; }

    gpio_num_t pin_ = GPIO_NUM_NC;
    bool active_high_ = true;
    bool configured_ = false;
};

class GpioIn {
public:
    GpioIn() = default;
    ~GpioIn() = default;

    GpioIn(const GpioIn&) = delete;
    GpioIn& operator=(const GpioIn&) = delete;

    esp_err_t configure(gpio_num_t pin, bool active_high);

    bool present() const { return configured_; }
    bool active() const
    {
        if (!configured_) {
            return false;
        }
        return gpio_get_level(pin_) == (active_high_ ? 1 : 0);
    }

private:
    gpio_num_t pin_ = GPIO_NUM_NC;
    bool active_high_ = false;
    bool configured_ = false;
};

// Porta UART in modalita' RS485 half duplex.
//
// Il pin DE/RE del transceiver viene pilotato dall'hardware come RTS: l'UART
// dell'ESP32 lo alza prima di trasmettere e lo abbassa a trasmissione finita.
// E' preferibile al pilotaggio da software, che a 2400 bps sbaglierebbe
// facilmente il momento del rilascio del bus.
class UartPort {
public:
    UartPort() = default;
    ~UartPort();

    UartPort(const UartPort&) = delete;
    UartPort& operator=(const UartPort&) = delete;

    esp_err_t configure(uart_port_t port, gpio_num_t tx, gpio_num_t rx, gpio_num_t de_re,
                        uint32_t baud, uart_parity_t parity, size_t rx_buffer = 512);

    bool installed() const { return installed_; }
    uart_port_t port() const { return port_; }

    esp_err_t flush_input() const;
    int write(const uint8_t* data, size_t len) const;
    int read(uint8_t* data, size_t len, TickType_t timeout) const;
    esp_err_t wait_tx_done(TickType_t timeout) const;

private:
    uart_port_t port_ = UART_NUM_MAX;
    bool installed_ = false;
};

}  // namespace raii
}  // namespace watercontrol
