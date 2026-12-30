#pragma once

#include <cstdint>
#include <string_view>

namespace ot3::settings {

/// Why a request was refused. Then nothing has changed.
enum class Refusal : std::uint8_t {
    None,
    BrokenJson,  ///< not in the original, see SettingsDeviations::broken_json_refused; json_break() tells the place
    ModulationMissing,
    ModulationRange,
    LoopFlagMissing,
    MemberIdMissing,
    RoomLimits,       ///< not in the original, see SettingsDeviations::room_limits_checked
    ScheduleTooLong,  ///< not in the original, see SettingsDeviations::long_schedule_refused
    NoSchedule,       ///< not in the original, see SettingsDeviations::schedule_checked
    PasswordTooLong,  ///< not in the original, see SettingsDeviations::password_length_checked
    NoSensorAddress,  ///< not in the original, see SettingsDeviations::sensor_address_kept
    SensorAddress,    ///< not in the original, see SettingsDeviations::sensor_address_checked
    SensorMode,       ///< not in the original, see SettingsDeviations::left_out_told
    NoHold,           ///< not in the original, see ScheduleDeviations::refused_hold_told
    HoldMode,
    HoldTemperature,       ///< not in the original, see ScheduleDeviations::hold_numbers_checked
    HoldMinutes,           ///< not in the original, as before
    HoldMinutesBelowZero,  ///< not in the original, as before
    NoRoom,  ///< the texts together would be longer than TextPool::kCapacity allows; the original has no such limit
};
/// The text of the answer, that of the original where it has one.
[[nodiscard]] std::string_view text_of(Refusal refusal);

}  // namespace ot3::settings
