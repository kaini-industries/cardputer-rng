#pragma once
#include <Arduino.h>
#include <imu.h>
#include <utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>
#include <deque>

// The pinned ADV keyboard driver claims its interrupt input during setup.
constexpr int INPUT = 0;
inline void pinMode(int, int) {}

namespace m5 {
// Both the pinned TCA8418 driver and the startup check use this controller.
struct I2C_Class {
    std::deque<uint8_t> fifo;
    uint8_t registers[256]{};
    bool respond = true;
    int failedWrite = -1;
    bool failNextCount = false;

    bool readRegister(uint8_t addr, uint8_t reg, uint8_t* result, size_t length, uint32_t) {
        if (!respond || addr != 0x34 || length != 1) return false;
        if (reg == TCA8418_REG_INT_STAT) {
            *result = fifo.empty() ? 0 : TCA8418_REG_STAT_K_INT;
        } else if (reg == TCA8418_REG_KEY_LCK_EC) {
            if (failNextCount) {
                failNextCount = false;
                return false;
            }
            *result = fifo.size();
        } else if (reg == TCA8418_REG_KEY_EVENT_A && !fifo.empty()) {
            *result = fifo.front();
            fifo.pop_front();
        } else {
            *result = registers[reg];
        }
        return true;
    }
};
inline I2C_Class In_I2C, Ex_I2C;
struct I2C_Device {
    I2C_Device(uint8_t addr, uint32_t freq, I2C_Class* bus) : addr(addr), freq(freq), bus(bus) {}
    bool writeRegister8(uint8_t reg, uint8_t value) {
        if (!bus->respond || addr != 0x34 || reg == bus->failedWrite) return false;
        bus->registers[reg] = value;
        return true;
    }
    uint8_t readRegister8(uint8_t reg) {
        uint8_t value = 0;
        bus->readRegister(addr, reg, &value, 1, freq);
        return value;
    }
    uint8_t addr;
    uint32_t freq;
    I2C_Class* bus;
};

enum class board_t { board_M5Cardputer, board_M5CardputerADV };
struct Button_Class {
    bool pressed = false;
    bool isPressed() const { return pressed; }
};
struct Speaker_Class {};
struct Mic_Class {};
struct Power_Class {};
struct M5GFX {
    std::string message;
    void fillScreen(int) {}
    void setTextColor(int) {}
    void setCursor(int, int) {}
    void println(const char* text) { message = text; }
};
struct M5Unified {
    struct config_t {};
    M5GFX Display;
    Power_Class Power;
    Speaker_Class Speaker;
    Mic_Class Mic;
    IMU_Class Imu;
    Button_Class btnA;
    Button_Class& getButton(int) { return btnA; }
    I2C_Class& In_I2C = m5::In_I2C;
    void begin(config_t = {}) {}
    void update() {}
    size_t getDisplayCount() const { return 1; }
    board_t getBoard() const { return board_t::board_M5CardputerADV; }
};
}
inline m5::M5Unified M5;
