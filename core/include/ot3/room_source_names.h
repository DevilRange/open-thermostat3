#pragma once

#include <array>
#include <string_view>

#include "ot3/settings.h"

namespace ot3::settings {

/// The room sensors as the web page and MQTT call them, in the order of control::RoomSource and of the numbers in the
/// setting TempSource (spec 03a, 4.4).
inline constexpr std::array<std::string_view, 4> kRoomSourceNames = {"BuiltIn", "MQTT", "Bluetooth", "External"};

/// The name of the chosen one.
[[nodiscard]] std::string_view room_source_name(const Settings& settings);

}  // namespace ot3::settings
