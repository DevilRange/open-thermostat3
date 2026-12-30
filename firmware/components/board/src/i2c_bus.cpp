#include "ot3/board/i2c_bus.h"

#include <esp_err.h>

#include "ot3/board/pins.h"
#include "ot3/board/require.h"

namespace ot3::board {
namespace {

constexpr int kProbeTimeoutMs = 50;
constexpr std::uint8_t kGlitchFilter = 7;
constexpr std::uint32_t kClockHz = 400'000;

}  // namespace

i2c_master_bus_handle_t I2cBus::handle() {
    if (handle_ == nullptr) {
        // NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization): the clock source is set below
        i2c_master_bus_config_t config{};
        config.i2c_port = I2C_NUM_0;
        config.sda_io_num = pins::kI2cData;
        config.scl_io_num = pins::kI2cClock;
        config.clk_source = I2C_CLK_SRC_DEFAULT;
        config.glitch_ignore_cnt = kGlitchFilter;
        config.flags.enable_internal_pullup = 1;
        require(i2c_new_master_bus(&config, &handle_));
    }
    return handle_;
}

bool I2cBus::probe(std::uint8_t address) {
    return i2c_master_probe(handle(), address, kProbeTimeoutMs) == ESP_OK;
}

void I2cBus::reset() {
    static_cast<void>(i2c_master_bus_reset(handle()));
}

void I2cDevice::add(std::uint8_t address) {
    if (handle_ != nullptr) {
        return;
    }
    i2c_device_config_t config{};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = kClockHz;
    require(i2c_master_bus_add_device(bus_.handle(), &config, &handle_));
}

bool I2cDevice::write(std::span<const std::uint8_t> bytes) {
    return i2c_master_transmit(handle_, bytes.data(), bytes.size(), timeout_ms_) == ESP_OK;
}

bool I2cDevice::read(std::span<std::uint8_t> answer) {
    return i2c_master_receive(handle_, answer.data(), answer.size(), timeout_ms_) == ESP_OK;
}

bool I2cDevice::write_then_read(std::span<const std::uint8_t> bytes, std::span<std::uint8_t> answer) {
    return i2c_master_transmit_receive(handle_, bytes.data(), bytes.size(), answer.data(), answer.size(),
                                       timeout_ms_) == ESP_OK;
}

}  // namespace ot3::board
