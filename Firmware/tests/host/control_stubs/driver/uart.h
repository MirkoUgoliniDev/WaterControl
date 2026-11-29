#pragma once
#include "fake.hpp"
#include <algorithm>
#include <deque>

using uart_port_t = int;
using uart_parity_t = int;
constexpr int UART_NUM_0 = 0, UART_NUM_2 = 2, UART_NUM_MAX = 3;
constexpr int UART_PARITY_DISABLE = 0, UART_PARITY_EVEN = 2, UART_PARITY_ODD = 3;
constexpr int ESP_ERR_INVALID_CRC = 20;

namespace watercontrol::raii {
inline std::deque<uint8_t> uart_response;
inline bool uart_echo = false;
inline bool uart_timeout = false;
inline unsigned uart_writes = 0;
inline std::vector<uint8_t> uart_request;
inline std::vector<uint8_t> uart_reply;
class UartPort {
public:
    int configure(int, int, int, int, uint32_t, int) { return ESP_OK; }
    int flush_input() const { uart_response.clear(); return ESP_OK; }
    int write(const uint8_t* bytes, size_t size) const {
        ++uart_writes;
        uart_request.assign(bytes, bytes + size);
        if (uart_timeout) return static_cast<int>(size);
        if (uart_echo) uart_response.insert(uart_response.end(), bytes, bytes + size);
        uart_response.insert(uart_response.end(), uart_reply.begin(), uart_reply.end());
        return static_cast<int>(size);
    }
    int wait_tx_done(TickType_t) const { return ESP_OK; }
    int read(uint8_t* bytes, size_t size, TickType_t timeout) const {
        size_t read = 0;
        while (read < size && !uart_response.empty()) {
            bytes[read++] = uart_response.front(); uart_response.pop_front();
        }
        if (read != size) fake_ticks += timeout;
        return static_cast<int>(read);
    }
};
}
