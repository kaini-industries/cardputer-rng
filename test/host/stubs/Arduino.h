#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>

using byte = uint8_t;
inline uint32_t clockMs = 0;
inline uint32_t millis() { return clockMs; }
inline void delay(unsigned long ms) { clockMs += ms; }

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
