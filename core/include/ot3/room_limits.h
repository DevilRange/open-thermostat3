#pragma once

#include "ot3/settings.h"

namespace ot3::settings {

struct RoomLimits {
    float lowest_c;
    float highest_c;
};

/// RoomSpMin and RoomSpMax for everybody who shows or applies them. If they are the wrong way round, they
/// count as if they were swapped.
[[nodiscard]] RoomLimits room_limits(const Settings& settings);

/// The value within RoomSpMin and RoomSpMax as in the original, for a hold without the corrections: if they are the
/// wrong way round, a value below RoomSpMin gives RoomSpMin and every other one at most RoomSpMax.
[[nodiscard]] float within_room_limits(const Settings& settings, float value_c);

/// The value within room_limits(), for the corrections of B60, which apply it again and again: a value that is right
/// once stays as it is.
[[nodiscard]] float kept_within_room_limits(const Settings& settings, float value_c);

/// Above 30 degrees and above the highest limit: nobody can have asked for that heat, so a target from the storage, the
/// schedule or a backup is not used then (docs/design-decisions.md, 59). One that is only outside of room_limits() is.
[[nodiscard]] bool is_target_too_high(const Settings& settings, float target_c);

/// A target from the storage: the default instead of one that is too high. Not limited yet.
[[nodiscard]] float usable_target(const Settings& settings, float stored_c);

/// The target of a schedule point: usable_target() of it, within the limits (decision 59).
[[nodiscard]] float target_of_point(const Settings& settings, float point_c);

/// True if somebody has changed RoomSpMin or RoomSpMax since the settings were loaded.
[[nodiscard]] bool are_room_limits_changed(const Settings& settings);

}  // namespace ot3::settings
