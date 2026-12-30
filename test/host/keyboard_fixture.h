#pragma once

// Run the app with the pinned ADV keyboard reader, interrupt and register FIFO.
#include "main.cpp"
#include <esp_random.h>
#include <utility/Keyboard/KeyboardReader/IOMatrix.h>
#include <cassert>
#include <initializer_list>

// Keyboard_Class also references the original Cardputer's reader.
void IOMatrixKeyboardReader::begin() {}
void IOMatrixKeyboardReader::update() {}

namespace CardGFX::HAL {
bool init(uint8_t, uint8_t) {
    M5Cardputer.begin();
    return true;
}
void clear(uint16_t) {}
void pushRegion(int16_t, int16_t, uint16_t, uint16_t, const uint16_t*) {}
}

namespace {
// TCA8418 matrix positions, positive for down and negative for up.
constexpr int enter = 67, u = 36, y = 32, n = 44;
constexpr int fn = 3, ctrl = 4, shift = 7, opt = 8, alt = 14;
constexpr int period = 58, a = 13, space = 68, backtick = 1;

void enqueue(std::initializer_list<int> events, bool append = false) {
    auto& fifo = M5Cardputer.In_I2C.fifo;
    assert(keyboardInterrupt && (append || fifo.empty()) && fifo.size() + events.size() <= 10);
    for (int code : events) fifo.push_back(code > 0 ? code | 0x80 : -code);
    keyboardInterrupt(keyboardContext);
}

void expectNoSend(std::initializer_list<int> events) {
    enqueue(events);
    for (size_t remaining = events.size(); remaining; --remaining) {
        loop();
        assert(M5Cardputer.In_I2C.fifo.size() == remaining - 1);
        assert(Serial.sent.empty());
    }
    assert(!M5Cardputer.Keyboard.isPressed());
}

} // namespace
