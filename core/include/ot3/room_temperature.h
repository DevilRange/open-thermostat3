#pragma once

#include "ot3/sensor_rules.h"

namespace ot3::control {

struct RoomState {
    float raw_c = 0.0F;   ///< last value taken from the chosen source
    bool valid = false;   ///< a value was taken at least once since the restart
    bool ready = false;   ///< a good value was taken since the source was last not ready
    bool failed = false;  ///< the sensor-failure state
};

/// The room state after one settings pass with this reading (spec 01, 4.2). A source that is not ready changes neither
/// the value nor the failure state; a bad value is a failure at once and a good one ends it at once.
[[nodiscard]] RoomState next_room_state(const RoomState& previous, const SensorReading& reading);

}  // namespace ot3::control
