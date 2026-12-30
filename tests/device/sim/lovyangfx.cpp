// The calls that LovyanGFX 1.2.26 makes for this panel, after its source. tests/device/idf/lgfx/v1_init.hpp says what
// this proves and what not.
#include <driver/ledc.h>
#include <soc/lcd_cam_struct.h>

#include <format>
#include <lgfx/v1_init.hpp>
#include <optional>
#include <string>
#include <vector>

#include "sim/board.h"
#include "sim/kernel.h"

using ot3::sim::Kernel;

FakeLcdCam LCD_CAM;

void FakeRegister::write(std::uint32_t value) {
    value_ = value;
    Kernel::current().record("register", {{"name", std::string(name_)}, {"value", std::format("{:08x}", value)}});
}

esp_err_t ledc_set_duty(int speed_mode, int channel, std::uint32_t duty) {
    Kernel::current().record("ledc_set_duty", {{"speed_mode", speed_mode}, {"channel", channel}, {"duty", duty}});
    return ESP_OK;
}

esp_err_t ledc_update_duty(int speed_mode, int channel) {
    Kernel::current().record("ledc_update_duty", {{"speed_mode", speed_mode}, {"channel", channel}});
    return ESP_OK;
}

namespace lgfx {
namespace {

/// A command and its data bytes make one entry in the trace, as in the vectors.
struct CommandInProgress {
    std::uint8_t command = 0;
    std::vector<std::uint8_t> data;
};

std::optional<CommandInProgress>& command_in_progress() {
    static std::optional<CommandInProgress> command;
    return command;
}

void finish_command() {
    if (const auto& command = command_in_progress()) {
        Kernel::current().record("panel_command", {{"cmd", std::format("{:02x}", command->command)},
                                                   {"data", ot3::sim::hex(command->data)}});
        command_in_progress().reset();
    }
}

/// Data and clock of the panel's commands are also the UART of the STM32.
bool is_shared(int pin) {
    return pin == 11 || pin == 12;
}

}  // namespace

void gpio_hi(int /*pin*/) {
    finish_command();
}
void gpio_lo(int /*pin*/) {}
void pinMode(int pin, pin_mode_t /*mode*/) {
    if (is_shared(pin)) {
        ot3::sim::Board::current().connect_uart(false);
    }
}
gpio::pin_backup_t::pin_backup_t(int pin)
    : pin_(pin), uart_was_connected_(ot3::sim::Board::current().uart_connected()) {}
void gpio::pin_backup_t::restore() {
    if (is_shared(pin_)) {
        ot3::sim::Board::current().connect_uart(uart_was_connected_);
    }
}

/// The library waits n - 1 ticks and the rest without giving the processor away.
void delay(std::uint32_t milliseconds) {
    finish_command();
    Kernel::current().record("vTaskDelay", {{"ms", milliseconds - 1}});
    Kernel::current().sleep_ms(milliseconds - 1);
}

void Light_PWM::init(std::uint8_t brightness) {
    const int timer = (config_.pwm_channel / 2) % 4;
    Kernel::current().record("ledc_channel_config", {{"gpio", config_.pin_bl},
                                                     {"speed_mode", 0},
                                                     {"channel", config_.pwm_channel},
                                                     {"intr", 0},
                                                     {"timer", timer},
                                                     {"duty", 0},
                                                     {"hpoint", 0},
                                                     {"sleep_mode", 0}});
    Kernel::current().record(
        "ledc_timer_config",
        {{"speed_mode", 0}, {"duty_resolution", 9}, {"timer", timer}, {"freq_hz", config_.freq}, {"clk_cfg", 0}});
    setBrightness(brightness);
}

void Light_PWM::setBrightness(std::uint8_t brightness) {
    const unsigned duty = brightness == 0 ? 0U : ((brightness * 257U) + 64U) >> 7U;
    ledc_set_duty(0, config_.pwm_channel, duty);
    ledc_update_duty(0, config_.pwm_channel);
}

/// Only the two registers that the firmware changes later. The rest of the set-up is the library's.
void Bus_RGB::init() {
    LCD_CAM.lcd_clock.write(0xDF920406);
    LCD_CAM.lcd_user.write(0x71902000);
    LCD_CAM.lcd_user.write(0x71902000);
    LCD_CAM.lcd_user.write(0x79902000);
}

bool Panel_RGB::init(bool /*use_reset*/) {
    light_->init(0);
    delay(8);
    bus_->init();
    delay(64);
    return ot3::sim::Board::current().panel_works();
}

void Panel_RGB::writeCommand(std::uint32_t command, std::uint_fast8_t /*size*/) {
    finish_command();
    command_in_progress().emplace(CommandInProgress{.command = static_cast<std::uint8_t>(command), .data = {}});
}

void Panel_RGB::writeData(std::uint32_t data, std::uint_fast8_t /*size*/) {
    command_in_progress()->data.push_back(static_cast<std::uint8_t>(data));
}

bool LGFX_Device::init() {
    constexpr std::uint8_t kBrightnessAfterInit = 127;
    if (!panel_->init(true)) {
        return false;
    }
    setBrightness(kBrightnessAfterInit);
    return true;
}

void LGFX_Device::pushImage(std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
                            pixelcopy_t* copy) {
    constexpr auto kRowBytes = static_cast<std::int32_t>(ot3::sim::Board::kPictureRowBytes);
    ot3::sim::Bytes& picture = ot3::sim::Board::current().picture();
    const auto* source = static_cast<const std::uint16_t*>(copy->src_data);
    for (std::int32_t line = y; line < y + height; ++line) {
        for (std::int32_t column = x; column < x + width; ++column, ++source) {
            const auto at = static_cast<std::size_t>((line * kRowBytes) + (column * 2));
            picture.at(at) = static_cast<std::uint8_t>(*source >> 8U);
            picture.at(at + 1) = static_cast<std::uint8_t>(*source);
        }
    }
    if (Kernel::current().has_mutex()) {
        Kernel::current().record("draws_with_a_mutex");  // no call of the unit: a fault, because drawing takes long
    }
    Kernel::current().record(
        "esp_cache_msync",
        {{"offset", (y * kRowBytes) + (x * 2)}, {"size", ((height - 1) * kRowBytes) + (width * 2)}, {"flags", "0x14"}});
}

}  // namespace lgfx
