#pragma once

// Model the weak-pull board probe before either keyboard reader starts.
enum { GPIO_NUM_8 = 8, GPIO_NUM_9 = 9 };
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
