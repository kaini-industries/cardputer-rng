#pragma once
#include "../stubs/Arduino.h"
#include <algorithm>

#define IRAM_ATTR
constexpr int CHANGE = 1;
inline void (*keyboardInterrupt)(void*) = nullptr;
inline void* keyboardContext = nullptr;
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void attachInterruptArg(int, void (*handler)(void*), void* context, int) {
    keyboardInterrupt = handler;
    keyboardContext = context;
}
