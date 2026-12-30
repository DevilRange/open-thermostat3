#pragma once

#include <cstdint>
#include <lgfx/v1/platforms/esp32/Light_PWM.hpp>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>
#include <lgfx/v1/platforms/esp32s3/Panel_RGB.hpp>
#include <lgfx/v1_init.hpp>

#include "ot3/board/awake_lock.h"
#include "ot3/board/lock.h"

namespace ot3::board {

/// The ST7701 with the command list of the original in place of the one inside LovyanGFX.
class PanelDriver final : public lgfx::Panel_RGB {
public:
    /// `stm_lines`: StmLink::lines().
    explicit PanelDriver(Lock& stm_lines) : stm_lines_(stm_lines) {}

    bool init(bool use_reset) override;
    /// Takes GPIO 11 and 12 away from the UART of the STM32 for 119 ms and gives them back. The caller has the lock.
    void send_start_commands();

private:
    Lock& stm_lines_;
};

struct ScreenArea {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
};

/// The display: panel, pixel bus and backlight (specs/05e, sections 4 and 9). Not for two tasks at once.
class Panel : private Pinned {
public:
    static constexpr std::int32_t kWidth = 480;
    static constexpr std::int32_t kHeight = 480;

    /// `stm_lines`: StmLink::lines().
    explicit Panel(Lock& stm_lines) : driver_(stm_lines) {}

    /// First of all: 122 ms in which the panel starts.
    static void reset();
    /// Keeps the unit awake as long as pictures are sent to the panel.
    void hold_awake();
    /// Everything up to a black picture at half brightness, about 190 ms. False if memory or a DMA channel is missing.
    [[nodiscard]] bool start();

    void set_brightness(std::uint8_t brightness);
    /// `pixels`: RGB565 with the low byte first, rows one after the other.
    void draw(const ScreenArea& area, const void* pixels);

    /// Backlight, picture and panel off; the unit may sleep. Takes 122 ms.
    void turn_off();
    /// Undoes it, takes 119 ms. The caller has the lock of the STM32's lines. The picture is the one from before; the
    /// brightness has to be set after it.
    void turn_on();

private:
    void configure();

    AwakeLock awake_;
    lgfx::Light_PWM light_;
    lgfx::Bus_RGB bus_;
    PanelDriver driver_;
    lgfx::LGFX_Device device_;
};

}  // namespace ot3::board
