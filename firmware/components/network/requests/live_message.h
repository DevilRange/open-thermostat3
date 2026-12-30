#pragma once

#include <optional>
#include <string_view>

#include "json_printer.h"
#include "ot3/network/readings.h"
#include "ot3/settings.h"
#include "web_deviations.h"

/// The messages of the WebSocket `/ws` (spec 03c, 4.7).
namespace ot3::network {

/// Carries out a message of a browser, such as `c_target=20.5`. Anything unknown is ignored. A new target for the room
/// is only returned: MainLoop::set_room_setpoint() has to set it.
[[nodiscard]] std::optional<float> take_live_message(settings::Settings& settings, const Readings& readings,
                                                     const WebDeviations& fixes, std::string_view message);

/// The state that every browser gets, as the members of one JSON object.
void write_live_state(JsonPrinter& json, const settings::Settings& settings, const Readings& readings);

}  // namespace ot3::network
