#pragma once
#include <cassert>

enum gpio_num_t : int { GPIO_NUM_1 = 1 };
inline int gpio_set_level(gpio_num_t pin, unsigned level) {
    assert(pin == GPIO_NUM_1 && level == 1);
    return 0;
}
