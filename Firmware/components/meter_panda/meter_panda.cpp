#include "meter_panda.hpp"

#include <cmath>
#include <cstring>
#include <new>

#include "esp_log.h"
#include "esp_timer.h"

namespace watercontrol {

namespace {

const char* TAG = "meter_panda";

constexpr uint8_t kFuncReadHolding = 0x03;
constexpr uint16_t kStartRegister = 0;

// Indici dei registri, dal manuale Panda PWM-S.
constexpr uint16_t kRegFlow = 0;
constexpr uint16_t kRegTotal = 2;
constexpr uint16_t kRegLastMonth = 4;
constexpr uint16_t kRegWorkHours = 6;
constexpr uint16_t kRegStatus = 8;
constexpr uint16_t kRegReverse = 10;
constexpr uint16_t kRegPressure = 12;
constexpr uint16_t kRegTemperature = 14;

}  // namespace

uint16_t modbus_crc16(const uint8_t* data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x0001u) {
                crc = static_cast<uint16_t>((crc >> 1) ^ 0xA001u);
            } else {
                crc = static_cast<uint16_t>(crc >> 1);
            }
        }
    }
    return crc;
}

void MeterConfig::sanitize()
{
    const MeterConfig defaults{};

    // Questi campi arrivano dal portale HTTP e da NVS, dove possono essere stati
    // scritti da una versione precedente del firmware. Rifiutarli significava non
    // costruire il contatore, quindi nessuna lettura, quindi -- prima che
    // LeakGuard imparasse a misurare il silenzio dall'avvio -- un dispositivo che
    // non sorvegliava nulla senza dirlo. Un default funzionante e' sempre
    // preferibile a una sorveglianza assente.
    if (slave_addr == 0 || slave_addr > 247) {
        ESP_LOGW(TAG, "indirizzo slave %u fuori range Modbus (1-247), uso %u",
                 static_cast<unsigned>(slave_addr), static_cast<unsigned>(defaults.slave_addr));
        slave_addr = defaults.slave_addr;
    }
    if (baud < 300 || baud > 921600) {
        ESP_LOGW(TAG, "baud %lu fuori range, uso %lu", static_cast<unsigned long>(baud),
                 static_cast<unsigned long>(defaults.baud));
        baud = defaults.baud;
    }
    if (poll_ms < 1000) {
        // A 2400 bps una transazione dura oltre 300 ms: sotto il secondo il bus
        // non farebbe in tempo a liberarsi fra un ciclo e il successivo.
        ESP_LOGW(TAG, "poll_ms %lu troppo basso, uso 1000",
                 static_cast<unsigned long>(poll_ms));
        poll_ms = 1000;
    }
    if (response_timeout_ms == 0) {
        response_timeout_ms = defaults.response_timeout_ms;
    }
    // Limiti anche per NVS/configurazioni non provenienti dal portale: un
    // timeout di giorni impedirebbe l'arresto cooperativo del task.
    if (response_timeout_ms > 5000) response_timeout_ms = 5000;
    if (poll_ms > 3600000) poll_ms = 3600000;
    if (retries > 5) retries = 5;
}

esp_err_t MeterConfig::validate() const
{
    if (task_stack < 2048 || task_priority >= configMAX_PRIORITIES) {
        ESP_LOGE(TAG, "stack/priorita' task non validi");
        return ESP_ERR_INVALID_ARG;
    }
    // Restano rifiuti solo i pin: non esiste un default sensato per un GPIO
    // sbagliato, e installare il driver UART su pin non validi fallirebbe
    // comunque poco piu' avanti con un errore meno leggibile.
    if (!GPIO_IS_VALID_OUTPUT_GPIO(tx_gpio) || !GPIO_IS_VALID_GPIO(rx_gpio)) {
        ESP_LOGE(TAG, "tx_gpio/rx_gpio non validi");
        return ESP_ERR_INVALID_ARG;
    }
    if (tx_gpio == rx_gpio ||
        (de_re_gpio != GPIO_NUM_NC &&
         (!GPIO_IS_VALID_OUTPUT_GPIO(de_re_gpio) || de_re_gpio == tx_gpio || de_re_gpio == rx_gpio)) ||
        uart_port < UART_NUM_0 || uart_port >= UART_NUM_MAX ||
        (parity != UART_PARITY_DISABLE && parity != UART_PARITY_EVEN && parity != UART_PARITY_ODD)) {
        ESP_LOGE(TAG, "configurazione UART/pin/parita' non valida");
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

std::unique_ptr<PandaMeter> PandaMeter::create(const MeterConfig& config,
                                             MeterCallback callback, void* ctx)
{
    MeterConfig checked = config;
    checked.sanitize();
    if (checked.validate() != ESP_OK) {
        return nullptr;
    }

    std::unique_ptr<PandaMeter> meter(new (std::nothrow) PandaMeter());
    if (!meter) return nullptr;
    // Publish the initial callback before init() creates the polling task.
    // On SMP that task can deliver its first sample before the factory returns.
    meter->callback_ = callback;
    meter->callback_ctx_ = ctx;
    if (meter->init(checked) != ESP_OK) {
        return nullptr;
    }
    return meter;
}

esp_err_t PandaMeter::init(const MeterConfig& config)
{
    cfg_ = config;

    if (!mutex_.valid() || !bus_mutex_.valid() || !task_exited_.valid()) {
        ESP_LOGE(TAG, "allocazione primitive FreeRTOS fallita");
        return ESP_ERR_NO_MEM;
    }

    const esp_err_t err = uart_.configure(cfg_.uart_port, cfg_.tx_gpio, cfg_.rx_gpio,
                                          cfg_.de_re_gpio, cfg_.baud, cfg_.parity);
    if (err != ESP_OK) {
        return err;
    }

    running_ = true;
    if (xTaskCreate(&PandaMeter::task_trampoline, "meter_panda", cfg_.task_stack, this,
                    cfg_.task_priority, &task_) != pdPASS) {
        running_ = false;
        task_ = nullptr;
        ESP_LOGE(TAG, "creazione del task fallita");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "contatore Panda su UART%d, slave 0x%02X, polling ogni %lu ms",
             static_cast<int>(cfg_.uart_port), static_cast<unsigned>(cfg_.slave_addr),
             static_cast<unsigned long>(cfg_.poll_ms));
    return ESP_OK;
}

PandaMeter::~PandaMeter()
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
    // uart_ rilascia il driver UART nel proprio distruttore.
    ESP_LOGI(TAG, "contatore rilasciato (%lu letture, %lu errori)",
             static_cast<unsigned long>(successes_), static_cast<unsigned long>(errors_));
}

void PandaMeter::task_trampoline(void* arg)
{
    static_cast<PandaMeter*>(arg)->task_main();
}

void PandaMeter::task_main()
{
    while (running_) {
        MeterReading reading{};
        const esp_err_t err = poll_once(reading);

        if (err == ESP_OK) {
            MeterCallback cb = nullptr;
            void* ctx = nullptr;
            {
                raii::Lock lock(mutex_);
                cb = callback_;
                ctx = callback_ctx_;
            }
            if (cb != nullptr) {
                cb(reading, ctx);
            }
        }

        // Attesa interrompibile: il distruttore notifica per svegliare subito.
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cfg_.poll_ms));
    }

    task_exited_.give();
    raii::task_exit_park();
}

esp_err_t PandaMeter::poll_once(MeterReading& out)
{
    out = {}; // un errore non deve lasciare valid=true dalla chiamata precedente
    // Protegge l'intero ciclo, inclusi decode/timestamp/pubblicazione: un
    // secondo poll non puo' sovrascrivere last_ con una risposta piu' vecchia.
    raii::Lock bus(bus_mutex_);
    if (!running_) return ESP_ERR_INVALID_STATE;
    uint16_t regs[kRegisterCount] = {};
    esp_err_t err = ESP_FAIL;

    for (unsigned attempt = 0; attempt <= cfg_.retries; ++attempt) {
        if (!running_) return ESP_ERR_INVALID_STATE;
        err = transact(regs, kRegisterCount);
        if (err == ESP_OK) {
            break;
        }
        if (attempt < cfg_.retries) {
            ESP_LOGW(TAG, "tentativo %u fallito (%s), riprovo",
                     static_cast<unsigned>(attempt + 1), esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }

    if (err != ESP_OK) {
        raii::Lock lock(mutex_);
        ++errors_;
        ESP_LOGE(TAG, "lettura fallita dopo %u tentativi: %s",
                 static_cast<unsigned>(cfg_.retries + 1), esp_err_to_name(err));
        return err;
    }

    if (!decode(regs, out)) {
        raii::Lock lock(mutex_);
        ++errors_;
        return ESP_ERR_INVALID_RESPONSE;
    }
    out.valid = true;
    out.timestamp_us = esp_timer_get_time();

    bool first = false;
    {
        raii::Lock lock(mutex_);
        first = (successes_ == 0);
        ++successes_;
        last_ = out;
        std::memcpy(raw_, regs, sizeof(raw_));
    }

    // La console puo' rallentare: non tenere il mutex delle letture mentre
    // si stampano quattordici righe, bloccando la telemetria/sorveglianza.
    if (first) {
        ESP_LOGI(TAG, "prima lettura, registri grezzi:");
        for (uint16_t i = 0; i < kRegisterCount; i += 2) {
            ESP_LOGI(TAG, "  reg[%2u]=0x%04X reg[%2u]=0x%04X", i, regs[i],
                     i + 1, regs[i + 1]);
        }
    }

    ESP_LOGI(TAG, "flusso=%.3f m3/h totale=%.4f m3 T=%.2f C p=%.3f MPa stato=%lu",
             static_cast<double>(out.flow_m3h), static_cast<double>(out.total_m3),
             static_cast<double>(out.temperature_c), static_cast<double>(out.pressure_mpa),
             static_cast<unsigned long>(out.status_code));

    return ESP_OK;
}

esp_err_t PandaMeter::transact(uint16_t* regs, uint16_t count)
{
    // I buffer di receive_response() sono dimensionati su kRegisterCount, non su
    // count: una richiesta piu' lunga scriverebbe oltre la loro fine con dati che
    // arrivano dal bus. Oggi l'unico chiamante passa kRegisterCount, ma la
    // protezione non deve dipendere da quella coincidenza.
    if (count == 0 || count > kRegisterCount) {
        ESP_LOGE(TAG, "count %u fuori range (max %u)", static_cast<unsigned>(count),
                 static_cast<unsigned>(kRegisterCount));
        return ESP_ERR_INVALID_ARG;
    }

    const esp_err_t flush = uart_.flush_input();
    if (flush != ESP_OK) return flush;

    esp_err_t err = send_request(kStartRegister, count);
    if (err != ESP_OK) {
        return err;
    }

    return receive_response(regs, count);
}

esp_err_t PandaMeter::send_request(uint16_t start, uint16_t count)
{
    uint8_t frame[8];
    frame[0] = cfg_.slave_addr;
    frame[1] = kFuncReadHolding;
    frame[2] = static_cast<uint8_t>(start >> 8);
    frame[3] = static_cast<uint8_t>(start & 0xFF);
    frame[4] = static_cast<uint8_t>(count >> 8);
    frame[5] = static_cast<uint8_t>(count & 0xFF);

    const uint16_t crc = modbus_crc16(frame, 6);
    frame[6] = static_cast<uint8_t>(crc & 0xFF);  // CRC little endian sul filo
    frame[7] = static_cast<uint8_t>(crc >> 8);

    if (uart_.write(frame, sizeof(frame)) != static_cast<int>(sizeof(frame))) {
        return ESP_FAIL;
    }
    // In half duplex bisogna attendere la fine della trasmissione prima che il
    // transceiver rilasci il bus, altrimenti si perde l'inizio della risposta.
    return uart_.wait_tx_done(pdMS_TO_TICKS(cfg_.response_timeout_ms));
}

esp_err_t PandaMeter::receive_response(uint16_t* regs, uint16_t count)
{
    const TickType_t timeout = pdMS_TO_TICKS(cfg_.response_timeout_ms);

    // Intestazione: indirizzo, function code, numero di byte dati. I moduli a
    // direzione automatica e i bus non polarizzati generano spesso un byte spurio
    // (0x00/0xFF) al cambio di direzione: allineato solo al primo byte, ogni
    // tentativo falliva e il contatore risultava muto. Si scartano al massimo
    // kMaxLeadingJunk byte prima dell'indirizzo dello slave.
    uint8_t header[3];
    unsigned skipped = 0;
    for (;;) {
        if (uart_.read(header, 1, timeout) != 1) return ESP_ERR_TIMEOUT;
        if (header[0] == cfg_.slave_addr || skipped == kMaxLeadingJunk) break;
        ++skipped;
    }
    if (uart_.read(header + 1, 2, timeout) != 2) return ESP_ERR_TIMEOUT;
    if (skipped != 0 && header[0] == cfg_.slave_addr) {
        ESP_LOGW(TAG, "scartati %u byte spuri prima della risposta", skipped);
    }

    // Identifica l'eco dal contenuto, mai dal tempo di arrivo. Il task puo'
    // essere deschedulato dopo TX e trovare gia' l'intera risposta nella FIFO.
    // La richiesta parte da registro zero; una risposta valida ha byte_count>0.
    if (header[0] == cfg_.slave_addr && header[1] == kFuncReadHolding && header[2] == 0) {
        uint8_t echo[8] = {header[0], header[1], header[2], 0, 0, 0, 0, 0};
        if (uart_.read(echo + 3, 5, timeout) != 5) return ESP_ERR_TIMEOUT;
        const uint16_t expected_crc = modbus_crc16(echo, 6);
        if (echo[3] != 0 || echo[4] != static_cast<uint8_t>(count >> 8) ||
            echo[5] != static_cast<uint8_t>(count) ||
            echo[6] != static_cast<uint8_t>(expected_crc) ||
            echo[7] != static_cast<uint8_t>(expected_crc >> 8)) return ESP_ERR_INVALID_RESPONSE;
        if (uart_.read(header, sizeof(header), timeout) != static_cast<int>(sizeof(header)))
            return ESP_ERR_TIMEOUT;
    }

    if (header[0] != cfg_.slave_addr) {
        ESP_LOGW(TAG, "risposta da slave 0x%02X, atteso 0x%02X", header[0], cfg_.slave_addr);
        return ESP_ERR_INVALID_RESPONSE;
    }

    if ((header[1] & 0x80u) != 0) {
        uint8_t tail[2];
        uart_.read(tail, sizeof(tail), timeout);
        ESP_LOGE(TAG, "eccezione Modbus 0x%02X", header[2]);
        return ESP_ERR_INVALID_RESPONSE;
    }

    if (header[1] != kFuncReadHolding) {
        ESP_LOGW(TAG, "function code inatteso 0x%02X", header[1]);
        return ESP_ERR_INVALID_RESPONSE;
    }

    const uint8_t byte_count = header[2];
    if (byte_count != count * 2) {
        ESP_LOGW(TAG, "byte count %u, attesi %u", static_cast<unsigned>(byte_count),
                 static_cast<unsigned>(count * 2));
        return ESP_ERR_INVALID_RESPONSE;
    }

    uint8_t payload[kRegisterCount * 2 + 2];  // dati + CRC
    const size_t to_read = static_cast<size_t>(byte_count) + 2;
    if (uart_.read(payload, to_read, timeout) != static_cast<int>(to_read)) {
        return ESP_ERR_TIMEOUT;
    }

    // Il CRC copre l'intero frame: intestazione + dati.
    uint8_t whole[3 + kRegisterCount * 2];
    std::memcpy(whole, header, sizeof(header));
    std::memcpy(whole + sizeof(header), payload, byte_count);

    const uint16_t crc_calc = modbus_crc16(whole, sizeof(header) + byte_count);
    const uint16_t crc_recv = static_cast<uint16_t>(payload[byte_count]) |
                              static_cast<uint16_t>(payload[byte_count + 1] << 8);

    if (crc_calc != crc_recv) {
        ESP_LOGW(TAG, "CRC errato: calcolato 0x%04X, ricevuto 0x%04X", crc_calc, crc_recv);
        return ESP_ERR_INVALID_CRC;
    }

    for (uint16_t i = 0; i < count; ++i) {
        regs[i] = static_cast<uint16_t>((payload[i * 2] << 8) | payload[i * 2 + 1]);
    }
    return ESP_OK;
}

float PandaMeter::decode_float(const uint16_t* regs, uint16_t index) const
{
    const uint16_t low = (cfg_.word_order == MeterWordOrder::LowWordFirst) ? regs[index]
                                                                          : regs[index + 1];
    const uint16_t high = (cfg_.word_order == MeterWordOrder::LowWordFirst) ? regs[index + 1]
                                                                           : regs[index];

    const uint32_t bits = (static_cast<uint32_t>(high) << 16) | low;
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool PandaMeter::decode(const uint16_t* regs, MeterReading& out) const
{
    out.flow_m3h = decode_float(regs, kRegFlow);
    out.total_m3 = decode_float(regs, kRegTotal);
    out.last_month_m3 = decode_float(regs, kRegLastMonth);
    out.working_hours = decode_float(regs, kRegWorkHours);
    out.reverse_m3 = decode_float(regs, kRegReverse);
    out.pressure_mpa = decode_float(regs, kRegPressure);
    out.temperature_c = decode_float(regs, kRegTemperature);

    // Lo stato e' un float come gli altri campi: l'esempio del manuale riporta
    // reg8=0x0000 reg9=0x4000 come "Error Alarm (0x0002)", cioe' 2.0f.
    const float status = decode_float(regs, kRegStatus);
    if (std::isfinite(status) && status >= 0.0f && status <= 65535.0f &&
        status == std::floor(status)) {
        out.status_code = static_cast<uint32_t>(status);
    } else {
        out.status_code = (static_cast<uint32_t>(regs[kRegStatus + 1]) << 16) | regs[kRegStatus];
    }

    // decode_float e' un memcpy dei bit: qualunque pattern e' un float legale,
    // NaN e infiniti compresi. Un contatore a ultrasuoni emette NaN quando perde
    // il segnale sui trasduttori, e il CRC di quel frame e' regolare. Propagarlo
    // significava mandare in Idle la protezione perdite (ogni confronto con NaN
    // e' falso) lasciando pero' il contatore "disponibile", quindi senza che
    // nemmeno il criterio di silenzio potesse scattare.
    if (!std::isfinite(out.flow_m3h) || !std::isfinite(out.total_m3)) {
        ESP_LOGW(TAG, "registri con float non finito: portata %.3f, totale %.3f",
                 static_cast<double>(out.flow_m3h), static_cast<double>(out.total_m3));
        return false;
    }
    // Un contatore configurato in formato intero (CJ188, valori in L e L/h)
    // risponde con CRC valido, ma letti come float i suoi interi sono denormali
    // ~0: portata sempre nulla e perdita mai rilevata, senza alcun allarme. Un
    // contatore reale non emette mai denormali; il totale non e' mai negativo.
    if (std::fpclassify(out.flow_m3h) == FP_SUBNORMAL ||
        std::fpclassify(out.total_m3) == FP_SUBNORMAL || out.total_m3 < 0.0f) {
        ESP_LOGW(TAG, "portata/totale non plausibili (formato intero sul contatore?): "
                 "reg0..3=0x%04X 0x%04X 0x%04X 0x%04X",
                 regs[kRegFlow], regs[kRegFlow + 1], regs[kRegTotal], regs[kRegTotal + 1]);
        return false;
    }
    return true;
}

MeterReading PandaMeter::last() const
{
    raii::Lock lock(mutex_);
    return last_;
}

void PandaMeter::raw_registers(uint16_t out[kRegisterCount]) const
{
    raii::Lock lock(mutex_);
    std::memcpy(out, raw_, sizeof(raw_));
}

uint32_t PandaMeter::error_count() const
{
    raii::Lock lock(mutex_);
    return errors_;
}

uint32_t PandaMeter::success_count() const
{
    raii::Lock lock(mutex_);
    return successes_;
}

void PandaMeter::set_callback(MeterCallback cb, void* ctx)
{
    raii::Lock lock(mutex_);
    callback_ = cb;
    callback_ctx_ = ctx;
}

}  // namespace watercontrol
