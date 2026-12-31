#pragma once

#include <cstdint>
#include <optional>

#include "ot3/settings_pass.h"
#include "ot3/stm_messages.h"
#include "ot3/stm_receiver.h"

namespace ot3 {

/// Everything that belongs to the main loop: the settings pass with its sensors (spec 01, 4.1 to 4.4) and the receiver
/// for the UART of the STM32 (spec 02, 4.3), which reports the external sensor and carries the answers of the boiler.
class RoomSide {
public:
    explicit RoomSide(const Deviations& deviations) : sensors_(deviations) {}

    /// One byte of the UART. An answer that is complete with it goes to the boiler side.
    [[nodiscard]] std::optional<link::OpenThermAnswer> take_byte(std::uint32_t now_ms, std::uint8_t byte);

    /// The settings pass. Values of the other sources go to it directly.
    [[nodiscard]] control::SettingsPass& sensors() { return sensors_; }
    [[nodiscard]] const control::SettingsPass& sensors() const { return sensors_; }
    /// Brightness at the external sensor, for the display. Nothing before its first report.
    [[nodiscard]] std::optional<std::uint16_t> light() const { return light_; }
    /// The last answer to the status request. Only to be shown.
    [[nodiscard]] const std::optional<link::ChipStatus>& chip_status() const { return chip_status_; }
    /// Before the next request: an old answer must not look like the one to it.
    void forget_chip_status() { chip_status_.reset(); }

private:
    link::FrameReceiver receiver_;
    control::SettingsPass sensors_;
    std::optional<std::uint16_t> light_;
    std::optional<link::ChipStatus> chip_status_;
};

}  // namespace ot3
