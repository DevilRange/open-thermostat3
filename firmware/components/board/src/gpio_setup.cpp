#include "gpio_setup.h"

#include <cstdint>

#include "ot3/board/require.h"

namespace ot3::board {

void configure_pin(gpio_num_t pin, gpio_mode_t mode, gpio_pullup_t pull_up) {
    gpio_config_t config{};
    config.pin_bit_mask = std::uint64_t{1} << static_cast<unsigned>(pin);
    config.mode = mode;
    config.pull_up_en = pull_up;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    require(gpio_config(&config));
}

void set_pin(gpio_num_t pin, bool high) {
    require(gpio_set_level(pin, high ? 1 : 0));
}

}  // namespace ot3::board
