#pragma once

#include <cstdint>
#include <span>

#include "ot3/sensors_ble_packet.h"

namespace ot3::sensors {

/// Reads the service data of BTHome v2 (UUID 0xFCD2) after the UUID (B163, docs/features/F12-more-thermometers.md).
/// Ignored if it is encrypted, of another version, damaged, or without a temperature. Of several values of one kind the
/// first counts.
[[nodiscard]] ThermometerPacket read_bthome(std::span<const std::uint8_t> contents);

}  // namespace ot3::sensors
