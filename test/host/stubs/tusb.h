#pragma once
#include <Arduino.h>
#include <algorithm>
#include <cassert>

#define IRAM_ATTR
constexpr unsigned BOARD_TUD_RHPORT = 0;
constexpr unsigned CFG_TUD_CDC_TX_BUFSIZE = 64, CFG_TUD_CDC_EP_BUFSIZE = 64;
extern "C" void tud_event_hook_cb(uint8_t, uint32_t, bool);

// Model CDC0's circular software FIFO separately from controller ownership.
// Serial.sent records only bytes submitted to the mock controller.
inline struct TinyUsbMock {
    uint8_t fifo[CFG_TUD_CDC_TX_BUFSIZE]{};
    size_t head = 0, count = 0;
    bool busy = false, detached = false, clearFails = false;
    bool claimed = false, rejectTransfer = false, partialClear = false;
    const uint8_t* submitted = nullptr;
    size_t submittedLength = 0;
    void (*onClaim)() = nullptr;
    void (*onSubmit)() = nullptr;
    void (*onPoll)() = nullptr;
} cdc;

inline bool tud_inited() { return true; }
inline bool tud_cdc_connected() { return Serial.connected && !cdc.detached; }
inline bool tud_disconnect() { cdc.detached = true; return true; }
inline size_t tud_cdc_write_available() { return sizeof(cdc.fifo) - cdc.count; }
inline bool tud_cdc_write_clear() {
    if (cdc.clearFails) return false;
    cdc.head = 0;
    cdc.count = cdc.partialClear && cdc.count ? 1 : 0;
    return true;
}

inline size_t tud_cdc_write(const uint8_t* data, size_t size) {
    assert(tud_cdc_connected() && !cdc.busy && size < CFG_TUD_CDC_EP_BUFSIZE);
    if (Serial.failNextWrite) return Serial.write(data, size);
    size = std::min(size, tud_cdc_write_available());
    for (size_t i = 0; i < size; ++i)
        cdc.fifo[(cdc.head + cdc.count++) % sizeof(cdc.fifo)] = data[i];
    return size;
}

inline size_t tud_cdc_write_flush() {
    if (!tud_cdc_connected() || cdc.busy || cdc.claimed || !cdc.count) return 0;
    const auto sent = cdc.count;
    for (size_t i = 0; i < sent; ++i) {
        Serial.write(cdc.fifo + cdc.head, 1);
        cdc.head = (cdc.head + 1) % sizeof(cdc.fifo);
    }
    cdc.count = 0;
    Serial.flush();
    return sent;
}
