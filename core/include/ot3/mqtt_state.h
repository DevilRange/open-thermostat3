#pragma once

#include <optional>
#include <span>
#include <string_view>

#include "ot3/mqtt_deviations.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_topics.h"
#include "ot3/settings.h"

/// The messages with the state (spec 03d, 4.2 and 4.3). They are written into `buffer`; nothing is returned if it is
/// too small.
namespace ot3::mqtt {

/// `first_after_start`: adds the notice of the restart.
[[nodiscard]] std::optional<std::string_view> write_state(const DeviceId& id, const settings::Settings& settings,
                                                          const LiveValues& live, bool first_after_start,
                                                          const MqttDeviations& fixes, std::span<char> buffer);

/// Whether the heating curve is chosen with a source that it can replace when no value comes: with the last one, then
/// with 0 °C (see control::OutsideBridge). Without any value of the boiler's sensor since the start it is off: "none".
[[nodiscard]] bool tells_outside_fallback(const settings::Settings& settings, const MqttDeviations& fixes);

/// The schedule and whether it is on. A stored schedule that is not JSON, or only a text, is sent as an empty one,
/// which is how it acts (spec 03b, 4.1).
[[nodiscard]] std::optional<std::string_view> write_schedule(const settings::Settings& settings,
                                                             std::span<char> buffer);

}  // namespace ot3::mqtt
