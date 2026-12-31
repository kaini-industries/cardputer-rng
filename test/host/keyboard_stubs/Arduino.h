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

constexpr int INPUT = 0;
inline void pinMode(int pin, int mode) {
    assert(pin == GPIO_NUM_11 && mode == INPUT);
}
