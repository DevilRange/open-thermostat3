#pragma once

#include <cstdint>
#include <optional>

#include "ot3/stm_receiver.h"

namespace ot3::link {

/// Status byte of an answer (spec 02, 4.2). It comes from the UART, so other values are possible.
namespace answer_status {
inline constexpr std::uint8_t kNotInitialised = 0;
inline constexpr std::uint8_t kSuccess = 1;
inline constexpr std::uint8_t kInvalid = 2;
inline constexpr std::uint8_t kTimeout = 3;
}  // namespace answer_status

/// The boiler's word, or the STM32's notice that there was none.
struct OpenThermAnswer {
    std::uint32_t word = 0;
    std::uint8_t status = answer_status::kNotInitialised;
};

/// Raw values of the sensors on the STM32. Any bit pattern is possible, also NaN.
struct SensorReport {
    float temperature_c = 0.0F;
    std::uint16_t light = 0;
};

/// What the STM32 says about itself. The names are those of the maker's open component (spec 02, 4.2); nobody has
/// compared them with a real chip.
struct ChipStatus {
    std::uint8_t cpu_version = 0;
    std::uint8_t program_version = 0;
    std::uint8_t board_revision = 0;
    std::uint32_t uptime = 0;  ///< its unit is told nowhere
};

// Each decoder returns nothing if the frame has another ID or its payload does not have exactly the right size. Frames
// that no decoder takes are dropped.
[[nodiscard]] std::optional<OpenThermAnswer> decode_opentherm_answer(const ReceivedFrame& frame);
[[nodiscard]] std::optional<SensorReport> decode_sensor_report(const ReceivedFrame& frame);
/// Reply to the status request. The original ignores it; ours shows it and builds nothing on it (F15).
[[nodiscard]] std::optional<ChipStatus> decode_chip_status(const ReceivedFrame& frame);

}  // namespace ot3::link
