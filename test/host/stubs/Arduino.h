#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>

using byte = uint8_t;
inline uint32_t clockMs = 0;
inline uint32_t millis() { return clockMs; }
inline void (*clockTick)() = nullptr;
inline void delay(unsigned long ms) {
    if (!clockTick) {
        clockMs += ms;
        return;
    }
    while (ms--) {
        ++clockMs;
        clockTick();
    }
}

inline struct SerialMock {
    bool connected = true;
    unsigned flushes = 0;
    bool failNextWrite = false;
    void flush() { ++flushes; }
    std::string sent;
    operator bool() const { return connected; }
    void println(const char*) {}  // Boot diagnostics
    size_t write(const uint8_t* data, size_t size) {
        if (failNextWrite) {
            failNextWrite = false;
            connected = false;
        }
        if (!connected) return 0;
        sent.append(reinterpret_cast<const char*>(data), size);
        return size;
    }
} Serial;

constexpr unsigned SERIAL_8N1 = 0x800001c;
inline struct PrinterUartMock {
    bool active = false, failInit = false, failDrain = false, shortWrite = false;
    unsigned baud = 0, config = 0;
    int rx = -1, tx = -1;
    std::string sent;
    void begin(unsigned speed, unsigned frame, int readPin, int writePin) {
        active = !failInit;
        baud = speed;
        config = frame;
        rx = readPin;
        tx = writePin;
    }
    void end() { active = false; }
    operator bool() const { return active; }
} Serial1;
