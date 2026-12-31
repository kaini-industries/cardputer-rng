#pragma once

// Boot-only SDK surface. The normal keyboard suites use the pinned readers.
#include <Arduino.h>
#include <cassert>
#include <utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>

enum { GPIO_NUM_8 = 8, GPIO_NUM_9 = 9 };
namespace m5 {
enum class board_t { board_unknown, board_M5Cardputer, board_M5CardputerADV };
}
inline struct Board {
    m5::board_t type = m5::board_t::board_unknown;
    bool ready = false, display = true;
    struct Config {
        unsigned serial_baudrate = 0;
        bool internal_imu = false, external_imu = true, external_rtc = true;
        unsigned external_display_value = 1;
    };
    Config config() const { return {}; }
    void begin(Config cfg) {
        assert(cfg.internal_imu && !cfg.external_imu && !cfg.external_rtc && !cfg.external_display_value);
        ready = true;
    }
    m5::board_t getBoard() const { assert(ready); return type; }
    size_t getDisplayCount() const { assert(ready); return display; }
} M5;

namespace m5gfx {
enum class pin_mode_t { input, input_pullup, input_pulldown };
enum class Line { Floating, Low, High };
inline Line lines[2]{};
inline pin_mode_t modes[2]{};
inline unsigned samples = 0;
inline bool settled = false;
inline bool tied = false;
namespace gpio {
struct pin_backup_t {
    int index;
    pin_mode_t old;
    explicit pin_backup_t(int pin) : index(pin - 8), old(modes[index]) {}
    void restore() { modes[index] = old; }
};
}
inline void pinMode(int pin, pin_mode_t mode) {
    assert(M5.getBoard() == m5::board_t::board_M5Cardputer);
    assert(pin == 8 || pin == 9);
    modes[pin - 8] = mode;
    settled = false;
}
inline void delayMicroseconds(unsigned us) {
    assert(us > 0);
    settled = true;
    ++samples;
}
inline bool gpio_in(int pin) {
    assert(settled && (pin == 8 || pin == 9));
    const int index = tied ? 0 : pin - 8;
    if (lines[index] != Line::Floating) return lines[index] == Line::High;
    return modes[index] == pin_mode_t::input_pullup;
}
}

inline struct Cardputer {
    struct {
        unsigned probes = 0;
        bool present = false;
        bool readRegister(uint8_t address, uint8_t reg, uint8_t* result, size_t n, uint32_t hz) {
            assert(M5.getBoard() == m5::board_t::board_M5CardputerADV);
            assert(address == 0x34 && reg == TCA8418_REG_CFG && n == 1 && hz == 400000);
            ++probes;
            *result = 0;
            return present;
        }
    } In_I2C;
    struct {
        void setRotation(uint8_t) {}
        void setBrightness(uint8_t) {}
        void setColorDepth(uint8_t) {}
        void setSwapBytes(bool) {}
        void fillScreen(uint16_t) {}
        void pushImage(int, int, unsigned, unsigned, const uint16_t*) {}
        void fillRect(int, int, unsigned, unsigned, uint16_t) {}
    } Display;
    unsigned starts = 0;
    bool defaultReader = false;
    void begin(Board::Config cfg, bool enableKeyboard) {
        assert(M5.ready);
        M5.begin(cfg);
        ++starts;
        defaultReader = enableKeyboard;
    }
} M5Cardputer;
