#pragma once

#include "ot3/hybrid_pass.h"
#include "ot3/update/request_rules.h"
#include "ot3/update/state_text.h"

/// Inputs in which every field is given and nothing is known or in use, for tests that then change single fields. The
/// device program names all fields at once instead (coding standard, "Correctness on this device", 3).
namespace ot3::test {

inline constexpr hybrid::Inputs kNoInputs{
    .room_sensor = hybrid::RoomSensorNumber(0),
    .now_ms = 0,
    .room_c = hybrid::kNoValue,
    .target_c = hybrid::kNoValue,
    .outside_c = hybrid::kNoValue,
    .boiler = {},
    .hour = hybrid::kHourUnknown,
    .sensor_failed = false,
    .heating_enabled = false,
    .heat_pump_likely = false,
};
inline constexpr hybrid::Pass kNoPass{
    .in = kNoInputs,
    .dt_s = 0.0F,
    .error_k = hybrid::kNoValue,
    .ch_burning = false,
};
inline constexpr update::RequestHead kNoRequest{
    .sender = {},
    .host = {},
    .origin = {},
    .content_type = {},
    .length = {},
    .is_in_setup = false,
};
inline const update::UpdateState kNoUpdate{
    .installed = {},
    .is_previous_known = false,
    .previous = {},
    .slot_bytes = 0,
    .trial_seconds_left = 0,
    .last = {},
    .returns_by_itself = false,
};

}  // namespace ot3::test
