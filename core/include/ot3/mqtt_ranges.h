#pragma once

#include "ot3/mqtt_deviations.h"
#include "ot3/ot_boiler.h"
#include "ot3/settings.h"

/// The setpoints that are announced as possible, to Home Assistant (spec 03d, 4.7) and to the web page (spec 03c,
/// 4.7: `c_min` and `c_max`).
namespace ot3::mqtt {

struct SetpointRange {
    float lowest_c = 0.0F;
    float highest_c = 0.0F;

    friend bool operator==(const SetpointRange&, const SetpointRange&) = default;
};

/// As the limits are stored, also the wrong way round; settings::room_limits() gives them in order.
[[nodiscard]] SetpointRange room_range(const settings::Settings& settings);
/// Of the flow setpoint in mode manual: the lowest of CH max and the limits of the boiler, within 10 and 80. A limit
/// of 0 is one that the boiler has not told: it does not count if `unknown_is_open` (B53), otherwise as 10.
[[nodiscard]] SetpointRange manual_range(const settings::Settings& settings, const link::BoilerModel& boiler,
                                         bool unknown_is_open);
/// For Home Assistant and the screen: always 30 to 80. The dial of the web page follows the boiler, see
/// link::dhw_setpoint_choice() (docs/design-decisions.md, 46).
[[nodiscard]] SetpointRange hot_water_range();

/// The value, or the nearest one in the range (B60). In a range that is upside down, as that of the flow setpoint can
/// be, the highest value counts, because it protects the heating.
[[nodiscard]] float limited(float value_c, const SetpointRange& range);

}  // namespace ot3::mqtt
