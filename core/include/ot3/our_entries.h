#pragma once

#include <string_view>

#include "ot3/storage.h"

/// Our entries in the flash storage that are no settings. They stand in StoragePair::ours().
namespace ot3::our_entries {

inline constexpr std::string_view kSensorDifference = "roomSensDiff";  // F01, the learned difference of the sensors
inline constexpr std::string_view kOutsideSeen = "capOutSeen";         // B11, the boiler has an outside sensor
inline constexpr std::string_view kChLimit = "capChLimit";             // B79, the CH max that the boiler has from us
inline constexpr std::string_view kHoldLeft = "holdLeft";              // B37, the time that is left of a hold
inline constexpr std::string_view kPointTime = "pointAt";              // B30, the point that was applied last
inline constexpr std::string_view kPointValue = "pointValue";
// F05, its entities at Home Assistant are still to be withdrawn. The only one that a reset of the settings keeps.
inline constexpr std::string_view kBurnerAnnounced = "burnerTold";

}  // namespace ot3::our_entries

namespace ot3 {

/// A reset of the settings makes the unit as new: call this directly before its restart, so that nothing is written
/// again. The settings themselves are reset by settings::reset_to_defaults(). kChLimit stays: a reset removes CH max
/// too, and the boiler has to get its own maximum back after the restart.
void erase_our_other_entries(Storage& ours);

/// Call this at the first start after the original has run, before RoomSchedule is made: what we remember of schedule
/// and hold is older than what the original has done (docs/design-decisions.md, 66).
void forget_schedule_and_hold(Storage& ours);

}  // namespace ot3
