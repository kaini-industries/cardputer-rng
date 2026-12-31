#pragma once
#include <Arduino.h>
#include <imu.h>
#include <utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>
#include <utility/Keyboard/Keyboard_def.h>
#include <vector>

namespace m5 {
enum class board_t { board_M5Cardputer, board_M5CardputerADV };
}
inline struct Board {
    m5::IMU_Class Imu;
    void update() {}
    size_t getDisplayCount() const { return 1; }
    m5::board_t type = m5::board_t::board_M5CardputerADV;
    m5::board_t getBoard() const { return type; }
} M5;

struct Keyboard_Class {
    struct KeysState {
        bool shift = false, fn = false, opt = false, ctrl = false, alt = false;
        std::vector<char> word;
        std::vector<uint8_t> hid_keys;
    } state, reported;
    int previous = 0;
    void updateKeyList() {}
    void updateKeysState() {}
    int isPressed() const {
        return state.word.size() + state.hid_keys.size() + state.fn + state.shift
             + state.opt + state.ctrl + state.alt;
    }
    bool isChange() {
        int n = isPressed();
        bool changed = n != previous;
        previous = n;
        return changed;
    }
    KeysState& keysState() {
        // Fixtures specify printable characters and special usages separately.
        // The reader reports a physical (unshifted) usage for each character.
        reported = state;
        for (uint8_t key : state.word)
            reported.hid_keys.push_back(_kb_asciimap[key] & 0x7f);
        return reported;
    }
};
struct Button {
    bool pressed = false, released = false;
    bool isPressed() const { return pressed; }
    bool isHolding() const { return false; }
    bool wasPressed() const { return pressed; }
    bool wasReleased() const { return released; }
};
inline struct Cardputer {
    Keyboard_Class Keyboard;
    Button BtnA;
    struct {
        bool readRegister(uint8_t address, uint8_t reg, uint8_t* value, size_t size, uint32_t) {
            if (M5.getBoard() != m5::board_t::board_M5CardputerADV ||
                address != 0x34 || size != 1) return false;
            switch (reg) {
                case TCA8418_REG_KP_GPIO_1: *value = 0x7f; return true;
                case TCA8418_REG_KP_GPIO_2: *value = 0xff; return true;
                case TCA8418_REG_CFG: *value = TCA8418_REG_CFG_KE_IEN; return true;
                case TCA8418_REG_KEY_LCK_EC: *value = 0; return true;
                default: return false;
            }
        }
    } In_I2C;
    struct {
        std::string message;
        void fillScreen(uint16_t) {}
        void setTextColor(uint16_t) {}
        void setCursor(int, int) {}
        void println(const char* text) { message = text; }
    } Display;
    void update() {}
} M5Cardputer;
