#pragma once

#include <cstdint>
#include <optional>

#include "ot3/board/i2c_bus.h"

namespace ot3::board {

struct TouchPoint {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
};

/// The touch controller, a GT911 or an FT6xxx (specs/05e, section 5). Without one the unit works, but cannot be
/// operated at the screen.
class Touch : private Pinned {
public:
    explicit Touch(I2cBus& bus) : bus_(bus), gt911_(bus, kGt911TimeoutMs), ft6xxx_(bus, kFt6xxxTimeoutMs) {}

    /// Finds out which controller answers. Before start().
    void search();
    /// Resets and prepares it: 166 ms for a GT911, 510 ms for an FT6xxx, up to 7 s if it fails. Then poll() asks
    /// nothing.
    void start();
    /// The first finger, if there is one.
    [[nodiscard]] std::optional<TouchPoint> poll();

private:
    enum class Kind : std::uint8_t { None, Gt911, Ft6xxx };
    static constexpr int kGt911TimeoutMs = 50;
    static constexpr int kFt6xxxTimeoutMs = 100;

    static void reset_gt911();
    [[nodiscard]] bool refresh_gt911_configuration();
    void start_gt911();
    void start_ft6xxx();
    [[nodiscard]] std::optional<TouchPoint> poll_gt911();
    [[nodiscard]] std::optional<TouchPoint> poll_ft6xxx();

    I2cBus& bus_;
    I2cDevice gt911_;
    I2cDevice ft6xxx_;
    Kind kind_ = Kind::None;
    std::uint8_t address_ = 0;
};

}  // namespace ot3::board
