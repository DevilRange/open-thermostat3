#pragma once

#include <driver/gpio.h>

namespace ot3::board {

/// Without interrupt and pull-down, as all pins of this board are used. Wrong arguments end in a restart.
void configure_pin(gpio_num_t pin, gpio_mode_t mode, gpio_pullup_t pull_up = GPIO_PULLUP_DISABLE);
void set_pin(gpio_num_t pin, bool high);

}  // namespace ot3::board
