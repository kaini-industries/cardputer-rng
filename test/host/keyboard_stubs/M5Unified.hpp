#pragma once
#include <Arduino.h>
#include <imu.h>
#include <utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>
#include <cassert>
#include <deque>

namespace m5 {
// Both the pinned TCA8418 driver and the startup check use this controller.
struct I2C_Class {
    std::deque<uint8_t> fifo;
    uint8_t registers[256]{};
    bool respond = true;
    unsigned accesses = 0;
    int failedWrite = -1;
    int failedRead = -1;
    bool failAfterEvent = false;
    unsigned eventReads = 0;
    bool persistentReadFailure = false;
    unsigned readFailures = 0, writeFailures = 0;
    void (*afterStatusRead)() = nullptr;
    void (*afterEventRead)(uint8_t) = nullptr;
    bool overflow = false;
    bool failNextCount = false;
    bool emptyNextEvent = false;
    bool ignoreConfigWrite = false;
    unsigned cfgReads = 0, cfgWrites = 0;

    bool writeRegister8(uint8_t addr, uint8_t reg, uint8_t value, uint32_t freq) {
        ++accesses;
        if (!respond || addr != 0x34) return false;
        if (reg == failedWrite) {
            ++writeFailures;
            return false;
        }
        if (reg == TCA8418_REG_CFG) {
            assert(freq == 400000);
            ++cfgWrites;
            if (ignoreConfigWrite) return true;
        }
        registers[reg] = value;
        return true;
    }

    bool readRegister(uint8_t addr, uint8_t reg, uint8_t* result, size_t length, uint32_t freq) {
        ++accesses;
        if (reg == TCA8418_REG_CFG) {
            assert(addr == 0x34 && length == 1 && freq == 400000);
            ++cfgReads;
        }
        if (!respond || addr != 0x34 || length != 1) return false;
        if (reg == TCA8418_REG_KEY_EVENT_A) ++eventReads;
        if (reg == failedRead) {
            // Early failure leaves the event in the FIFO.
            ++readFailures;
            if (!persistentReadFailure) failedRead = -1;
            return false;
        }
        if (reg == TCA8418_REG_INT_STAT) {
            *result = fifo.empty() ? 0 : TCA8418_REG_STAT_K_INT;
            if (overflow) *result |= TCA8418_REG_STAT_OVR_FLOW_INT;
            if (afterStatusRead) {
                auto callback = afterStatusRead;
                afterStatusRead = nullptr;
                callback();
            }
        } else if (reg == TCA8418_REG_KEY_LCK_EC) {
            if (failNextCount) {
                failNextCount = false;
                return false;
            }
            *result = fifo.size();
        } else if (reg == TCA8418_REG_KEY_EVENT_A && !fifo.empty()) {
            if (emptyNextEvent) {
                emptyNextEvent = false;
                *result = 0;
                return true;
            }
            *result = fifo.front();
            fifo.pop_front();
            if (failAfterEvent) {
                // The peripheral advanced the FIFO and supplied the byte
                // before the bus reported a transaction completion error.
                failAfterEvent = false;
                ++readFailures;
                return false;
            }
        } else {
            *result = registers[reg];
        }
        if (reg == TCA8418_REG_KEY_EVENT_A && afterEventRead) afterEventRead(*result);
        return true;
    }
};
inline I2C_Class In_I2C, Ex_I2C;
struct I2C_Device {
    I2C_Device(uint8_t addr, uint32_t freq, I2C_Class* bus) : addr(addr), freq(freq), bus(bus) {}
    bool writeRegister8(uint8_t reg, uint8_t value) {
        return bus->writeRegister8(addr, reg, value, freq);
    }
    uint8_t readRegister8(uint8_t reg) {
        uint8_t value = 0;
        return bus->readRegister(addr, reg, &value, 1, freq) ? value : 0;
    }
    uint8_t addr;
    uint32_t freq;
    I2C_Class* bus;
};

enum class board_t { board_M5Cardputer, board_M5CardputerADV, board_unknown };
struct Button_Class {
    bool pressed = false;
    bool isPressed() const { return pressed; }
};
struct Speaker_Class {};
struct Mic_Class {};
struct Power_Class {};
struct M5GFX {
    std::string message;
    void setRotation(uint8_t) {}
    void setBrightness(uint8_t) {}
    void setColorDepth(uint8_t) {}
    void setSwapBytes(bool) {}
    void pushImage(int, int, unsigned, unsigned, const uint16_t*) {}
    void fillRect(int, int, unsigned, unsigned, uint16_t) {}
    void fillScreen(int) {}
    void setTextColor(int) {}
    void setCursor(int, int) {}
    void println(const char* text) { message = text; }
};
struct M5Unified {
    struct config_t {
        unsigned serial_baudrate = 0;
        bool internal_imu = false, external_imu = true, external_rtc = true;
        unsigned external_display_value = 1;
    };
    config_t config() const { return {}; }
    M5GFX Display;
    Power_Class Power;
    Speaker_Class Speaker;
    Mic_Class Mic;
    IMU_Class Imu;
    Button_Class btnA;
    Button_Class& getButton(int) { return btnA; }
    I2C_Class& In_I2C = m5::In_I2C;
    unsigned starts = 0;
    bool display = true;
    void begin() { ++starts; }
    void begin(config_t cfg) {
        assert(cfg.internal_imu && !cfg.external_imu && !cfg.external_rtc && !cfg.external_display_value);
        ++starts;
    }
    void update() {}
    size_t getDisplayCount() const { return display; }
    board_t type = board_t::board_M5CardputerADV;
    board_t getBoard() const { return type; }
};
}
inline m5::M5Unified M5;
