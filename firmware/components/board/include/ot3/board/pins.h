#pragma once

#include <driver/gpio.h>

#include <array>

/// Pins of the ESP32-S3 on this board (specs/05a-hardware-and-boot.md, 2.2).
namespace ot3::board::pins {

inline constexpr gpio_num_t kPanelReset = GPIO_NUM_43;
inline constexpr gpio_num_t kPanelSelect = GPIO_NUM_1;
inline constexpr gpio_num_t kPanelCommandClock = GPIO_NUM_12;  // the same line as kStmTransmit
inline constexpr gpio_num_t kPanelCommandData = GPIO_NUM_11;   // the same line as kStmReceive
inline constexpr gpio_num_t kPixelClock = GPIO_NUM_21;
inline constexpr gpio_num_t kPixelEnable = GPIO_NUM_45;
inline constexpr gpio_num_t kHorizontalSync = GPIO_NUM_5;
inline constexpr gpio_num_t kVerticalSync = GPIO_NUM_4;
/// Blue from bit 0, green, red up to bit 15.
inline constexpr std::array kPixelData{
    GPIO_NUM_6,  GPIO_NUM_7,  GPIO_NUM_15, GPIO_NUM_16, GPIO_NUM_8,  GPIO_NUM_0,  GPIO_NUM_9,  GPIO_NUM_14,
    GPIO_NUM_47, GPIO_NUM_48, GPIO_NUM_3,  GPIO_NUM_39, GPIO_NUM_40, GPIO_NUM_41, GPIO_NUM_42, GPIO_NUM_2,
};
inline constexpr gpio_num_t kBacklight = GPIO_NUM_46;

inline constexpr gpio_num_t kI2cData = GPIO_NUM_17;
inline constexpr gpio_num_t kI2cClock = GPIO_NUM_18;
inline constexpr gpio_num_t kTouchInterrupt = GPIO_NUM_10;  // with an FT6xxx its reset
inline constexpr gpio_num_t kTouchReset = GPIO_NUM_38;

inline constexpr gpio_num_t kStmTransmit = GPIO_NUM_12;
inline constexpr gpio_num_t kStmReceive = GPIO_NUM_11;
inline constexpr gpio_num_t kStmReset = GPIO_NUM_13;
inline constexpr gpio_num_t kStmBootSelect = GPIO_NUM_44;

}  // namespace ot3::board::pins
