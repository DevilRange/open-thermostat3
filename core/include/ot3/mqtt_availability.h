#pragma once

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/mqtt_deviations.h"
#include "ot3/mqtt_live.h"
#include "ot3/settings.h"

/// Which groups of entities have a value (spec 03d, 4.4).
namespace ot3::mqtt {

enum class Group : std::uint8_t {
    Climate,
    Bluetooth,
    PushedRoom,
    Builtin,
    Wired,
    Diyless,
    WeatherApi,
    OpenWeatherMap,
    OpenTherm,
    ScreenDim,
    ScreenOff,
    PushedOutside,  ///< not in the original (B51)
};
inline constexpr std::size_t kGroups = 12;

/// The key of the group in the message.
[[nodiscard]] std::string_view name_of(Group group);
/// The group that stands for this one in the message: in the original the pushed outside temperature has none and uses
/// that of the pushed room temperature (B51).
[[nodiscard]] Group group_in_use(Group group, bool outside_has_own_group);

/// One bit for each group, set if it is online.
using Availability = std::bitset<kGroups>;

[[nodiscard]] Availability availability_of(const settings::Settings& settings, const LiveValues& live,
                                           const MqttDeviations& fixes);

/// The message, or nothing if the buffer is too small.
[[nodiscard]] std::optional<std::string_view> write_availability(const Availability& online,
                                                                 const MqttDeviations& fixes, std::span<char> buffer);

}  // namespace ot3::mqtt
