#pragma once
#include "../stubs/Arduino.h"
#include <algorithm>
#include <driver/gpio.h>
#include <hal/gpio_ll.h>

#define IRAM_ATTR
constexpr int CHANGE = GPIO_INTR_ANYEDGE;
enum class InterruptFailure { None, Service, Handler };
inline InterruptFailure irqFailure = InterruptFailure::None;
inline void (*keyboardInterrupt)(void*) = nullptr;
inline void* keyboardContext = nullptr;
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void attachInterruptArg(int pin, void (*handler)(void*), void* context, int mode) {
    assert(pin == GPIO_NUM_11 && mode == CHANGE);
    if (irqFailure == InterruptFailure::Service) return;
    GPIO.pin[pin].int_type = mode;
    if (irqFailure == InterruptFailure::Handler) return;
    keyboardInterrupt = handler;
    keyboardContext = context;
    GPIO.pin[pin].int_ena = GPIO_LL_INTR_ENA;
}

// The original keyboard's 74HC138 selects one of eight active-low lines.
// Each bit in a line represents a closed switch on the matching input GPIO.
constexpr int INPUT = 0, OUTPUT = 1, INPUT_PULLUP = 2;
inline int pinModes[16]{};
inline unsigned scanLine = 0;
inline uint16_t matrixKeys[8]{};
inline void gpio_reset_pin(gpio_num_t pin) { pinModes[pin] = INPUT; }
inline void pinMode(int pin, int mode) { pinModes[pin] = mode; }
inline void digitalWrite(int pin, int value) {
    assert((pin == 8 || pin == 9 || pin == 11) && pinModes[pin] == OUTPUT);
    const unsigned mask = pin == 8 ? 1 : pin == 9 ? 2 : 4;
    if (value) scanLine |= mask;
    else scanLine &= ~mask;
}
inline int digitalRead(int pin) {
    assert(pinModes[pin] == INPUT_PULLUP);
    return !(matrixKeys[scanLine] & (1u << pin));
}
