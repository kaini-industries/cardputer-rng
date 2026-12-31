#pragma once
#include <cassert>

enum gpio_num_t { GPIO_NUM_1 = 1, GPIO_NUM_11 = 11 };
inline int gpio_set_level(gpio_num_t pin, unsigned level) {
    assert(pin == GPIO_NUM_1 && level == 1);
    return 0;
}
