#pragma once

// Master Modbus RTU per contatore ultrasonico Panda PWM-S su RS485.
//
// Dati dal manuale (docs/Contatore, "8. RS485 Modbus Protocol"):
//   - Modbus RTU, function code 0x03 (read holding registers)
//   - default di fabbrica 2400 bps, parita' pari, 8 bit dati, 1 stop (2400 8E1)
//   - CRC-16/Modbus
//   - i valori sono float IEEE-754 su 2 registri, WORD BASSA PER PRIMA
//     (verificato sull'esempio del manuale: reg0=0x3F7D reg1=0x40D9 -> 6.789)
//   - fra un byte e l'altro della risposta il contatore fa pause di circa 4 ms
//
// Mappa registri, lettura float da indirizzo 0 per 26 registri:
//   0-1    portata istantanea      m3/h
//   2-3    volume totale positivo  m3
//   4-5    volume ultimo mese      m3
//   6-7    ore di funzionamento    h
//   8-9    stato / allarme         float con il codice (0x0000 0x4000 -> 2)
//   10-11  volume inverso          m3
//   12-13  pressione               MPa
//   14-15  temperatura acqua       C
//   16-22  non definiti
//   23-25  orologio interno
//
// Cablaggio: 4 fili -- A (giallo), B (verde), GND (nero), alimentazione 9-24 V
// (rosso). La polarita' sbagliata puo' danneggiare il contatore.

#include <atomic>
#include <cstdint>
#include <memory>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "wc_raii.hpp"

namespace watercontrol {

struct MeterReading {
    float flow_m3h = 0.0f;
    float total_m3 = 0.0f;
    float last_month_m3 = 0.0f;
    float working_hours = 0.0f;
    float reverse_m3 = 0.0f;
    float pressure_mpa = 0.0f;
    float temperature_c = 0.0f;
    // Codice di allarme del contatore (0 = nessuno). Il manuale lo codifica come
    // float, come gli altri campi; se non e' un intero valido resta il pattern
    // grezzo dei due registri, cosi' la diagnosi non perde informazione.
    uint32_t status_code = 0;
    bool valid = false;
    int64_t timestamp_us = 0;
};

// Ordine delle due word che compongono un float. Il Panda usa LowWordFirst, ma
// e' configurabile perche' e' il primo punto in cui i cloni divergono.
enum class MeterWordOrder : uint8_t {
    LowWordFirst,   // reg[n] = word bassa, reg[n+1] = word alta  (Panda PWM-S)
    HighWordFirst,
};

struct MeterConfig {
    uart_port_t uart_port = UART_NUM_2;
    gpio_num_t tx_gpio = GPIO_NUM_NC;
    gpio_num_t rx_gpio = GPIO_NUM_NC;
    gpio_num_t de_re_gpio = GPIO_NUM_NC;  // pilotato come RTS in half duplex

    uint8_t slave_addr = 1;
    uint32_t baud = 2400;
    uart_parity_t parity = UART_PARITY_EVEN;  // default di fabbrica: 8E1

    uint32_t poll_ms = 10000;
    // Il contatore fa pause di ~4 ms fra i byte: i 57 byte della risposta durano
    // ~490 ms a 2400 baud, e il driver UART consegna i byte solo al timeout RX di
    // fine frame. La prima read attende quindi latenza + intero frame: con 800 ms
    // restavano ~265 ms per la latenza del contatore, che il manuale non dichiara.
    uint32_t response_timeout_ms = 1500;
    uint8_t retries = 2;

    MeterWordOrder word_order = MeterWordOrder::LowWordFirst;

    uint32_t task_stack = 4096;
    UBaseType_t task_priority = 4;

    // Riporta nel dominio valido i campi correggibili (indirizzo slave, baud,
    // periodo di polling). Chiamata da create() prima di validate().
    void sanitize();

    // Rifiuta solo cio' che non ha un default sensato: i pin.
    esp_err_t validate() const;
};

using MeterCallback = void (*)(const MeterReading& reading, void* ctx);

class PandaMeter {
public:
    // Numero di registri letti in un ciclo (float format, da indirizzo 0).
    static constexpr uint16_t kRegisterCount = 26;
    // Byte spuri tollerati prima dell'indirizzo dello slave in una risposta.
    static constexpr unsigned kMaxLeadingJunk = 4;

    // Installata prima di avviare il task: la callback puo' arrivare prima del
    // ritorno da create(). ctx deve essere pronto e vivere fino al distruttore.
    static std::unique_ptr<PandaMeter> create(const MeterConfig& config,
                                             MeterCallback callback = nullptr,
                                             void* ctx = nullptr);
    ~PandaMeter();

    PandaMeter(const PandaMeter&) = delete;
    PandaMeter& operator=(const PandaMeter&) = delete;
    PandaMeter(PandaMeter&&) = delete;
    PandaMeter& operator=(PandaMeter&&) = delete;

    // Ultima lettura valida. reading.valid == false finche' non ne arriva una.
    MeterReading last() const;

    // Interrogazione sincrona, fuori dal ciclo di polling. Bloccante.
    esp_err_t poll_once(MeterReading& out);

    // Registri grezzi dell'ultima risposta: utile per verificare l'ordine delle
    // word contro il contatore reale prima di fidarsi dei float decodificati.
    void raw_registers(uint16_t out[kRegisterCount]) const;

    uint32_t error_count() const;
    uint32_t success_count() const;

    // Invocata nel task del contatore a ogni lettura valida: non bloccare.
    void set_callback(MeterCallback cb, void* ctx);

private:
    PandaMeter() = default;

    esp_err_t init(const MeterConfig& config);

    static void task_trampoline(void* arg);
    void task_main();

    esp_err_t transact(uint16_t* regs, uint16_t count);
    esp_err_t send_request(uint16_t start, uint16_t count);
    esp_err_t receive_response(uint16_t* regs, uint16_t count);
    // false se un registro decodifica a un float non finito: la lettura va
    // scartata, non propagata.
    bool decode(const uint16_t* regs, MeterReading& out) const;
    float decode_float(const uint16_t* regs, uint16_t index) const;

    MeterConfig cfg_{};
    raii::UartPort uart_{};

    // Serializza l'uso del bus RS485. mutex_ protegge i dati (last_, raw_,
    // contatori, callback) ma NON la UART: poll_once() e' pubblica e documentata
    // come "interrogazione sincrona fuori dal ciclo di polling", quindi due
    // chiamanti finirebbero a fare da master contemporaneamente sullo stesso bus
    // e la flush_input() dell'uno cancellerebbe la risposta in arrivo per l'altro.
    raii::Mutex bus_mutex_{};

    raii::Mutex mutex_{};
    TaskHandle_t task_ = nullptr;
    // Fermato dal distruttore, letto dal task: std::atomic invece di volatile,
    // che non definisce alcun ordinamento fra i due.
    std::atomic<bool> running_{false};
    raii::BinarySemaphore task_exited_{};

    MeterReading last_{};
    uint16_t raw_[kRegisterCount] = {};
    uint32_t errors_ = 0;
    uint32_t successes_ = 0;

    MeterCallback callback_ = nullptr;
    void* callback_ctx_ = nullptr;
};

// CRC-16/Modbus, esposto perche' serve anche ai test e al debug dei frame.
uint16_t modbus_crc16(const uint8_t* data, size_t len);

}  // namespace watercontrol
