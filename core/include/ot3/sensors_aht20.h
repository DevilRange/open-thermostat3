#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "ot3/builtin_sensor.h"

namespace ot3::sensors {

// The bytes of the built-in sensor (spec 05b, section 4), for the driver behind control::BuiltinSensorPort. What the
// numbers mean and which of them count is in control::BuiltinSensor.

/// CRC-8 with the polynomial 0x31 and the start value 0xFF, highest bit first.
[[nodiscard]] std::uint8_t aht20_checksum(std::span<const std::uint8_t> bytes);

/// The sensor is still measuring, by the status byte that is read before each result. Nothing if that read failed:
/// then the result is read anyway.
[[nodiscard]] bool aht20_is_busy(std::optional<std::uint8_t> status);

/// Takes the 7 bytes of a result apart: status, humidity, temperature, checksum. `Done`, or `Failed` if the number of
/// bytes or the checksum is wrong. The busy bit in them is not looked at, as in the original.
[[nodiscard]] control::RawMeasurement decode_aht20_result(std::span<const std::uint8_t> result);

}  // namespace ot3::sensors
