#pragma once
#include <Arduino.h>
#include <cassert>
#include <esp_err.h>

constexpr int UART_NUM_1 = 1;
constexpr unsigned pdMS_TO_TICKS(unsigned ms) { return ms; }

inline int uart_wait_tx_done(int port, unsigned timeout) {
    assert(port == 1 && Serial1.active && timeout < 100);
    return Serial1.failDrain ? -1 : ESP_OK;
}

inline int uart_tx_chars(int port, const char* data, unsigned count) {
    assert(port == 1 && Serial1.active && count > 0);
    if (Serial1.shortWrite) --count;
    Serial1.sent.append(data, count);
    return count;
}
