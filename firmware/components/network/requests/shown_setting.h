#pragma once

#include <cstdint>
#include <string_view>

#include "json_printer.h"
#include "ot3/network/readings.h"
#include "ot3/settings.h"

namespace ot3::network {

/// How a setting looks in an answer.
enum class Shown : std::uint8_t {
    AsStored,
    OffsetInK,      ///< offset of a sensor, stored in steps of 0.05 K
    WhetherFilled,  ///< of a password: only whether there is one
};

struct ShownSetting {
    std::string_view name;
    settings::Id id{};
    Shown shown = Shown::AsStored;
};

void write_setting(JsonPrinter& json, const settings::Settings& settings, const ShownSetting& field);

/// Offset of a sensor in K.
[[nodiscard]] float offset_k(std::uint8_t stored_steps);

/// `roomFallbackMin`: for how many minutes the built-in sensor has stood in for the chosen one. Only while it does
/// (F01).
void write_fallback(JsonPrinter& json, const RoomSensorReadings& sensor);

}  // namespace ot3::network
