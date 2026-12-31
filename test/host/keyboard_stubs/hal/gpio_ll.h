#pragma once
#include <driver/gpio.h>
#include <esp_err.h>

// Only model the ESP32-S3 settings used by the ADV startup check.
constexpr auto GPIO_NUM_11 = static_cast<gpio_num_t>(11);
constexpr int GPIO_INTR_DISABLE = 0, GPIO_INTR_ANYEDGE = 3;
constexpr unsigned GPIO_LL_INTR_ENA = 1;
struct GpioRegisters {
    struct { int int_type = GPIO_INTR_DISABLE; unsigned int_ena = 0; } pin[16];
};
inline GpioRegisters GPIO;
inline unsigned irqDisables = 0;

inline int gpio_intr_disable(gpio_num_t pin) {
    assert(pin == GPIO_NUM_11);
    ++irqDisables;
    GPIO.pin[pin].int_ena = 0;
    return ESP_OK;
}

inline int gpio_set_intr_type(gpio_num_t pin, int type) {
    assert(pin == GPIO_NUM_11);
    GPIO.pin[pin].int_type = type;
    return ESP_OK;
}
