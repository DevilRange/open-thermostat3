#pragma once

#include <driver/i2c_master.h>

#include <cstdint>
#include <span>

#include "ot3/board/pinned.h"

namespace ot3::board {

/// The bus of the touch controller and the AHT20 (specs/05e, section 7).
class I2cBus : private Pinned {
public:
    /// Whether something answers at this address.
    [[nodiscard]] bool probe(std::uint8_t address);
    void reset();
    /// Creates the bus at the first call.
    [[nodiscard]] i2c_master_bus_handle_t handle();

private:
    i2c_master_bus_handle_t handle_ = nullptr;
};

/// One chip on the bus. All transfers return whether they went through.
class I2cDevice : private Pinned {
public:
    explicit I2cDevice(I2cBus& bus, int timeout_ms) : bus_(bus), timeout_ms_(timeout_ms) {}

    /// To be called before the first transfer. Further calls do nothing: each new entry takes memory for good (B121).
    void add(std::uint8_t address);
    [[nodiscard]] bool write(std::span<const std::uint8_t> bytes);
    [[nodiscard]] bool read(std::span<std::uint8_t> answer);
    [[nodiscard]] bool write_then_read(std::span<const std::uint8_t> bytes, std::span<std::uint8_t> answer);

private:
    I2cBus& bus_;
    int timeout_ms_;
    i2c_master_dev_handle_t handle_ = nullptr;
};

}  // namespace ot3::board
