#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

#include "ot3/settings.h"
#include "ot3/settings_deviations.h"

/// Which values the thermostat can work with (spec 03a, 4.5).
namespace ot3::settings {

struct Range {
    float lowest = 0.0F;
    float highest = 0.0F;
    bool or_zero = false;  ///< 0 is allowed too and means "none chosen"
};

/// What `/save-config` takes for a setting, in the form of the storage; nothing if it does not look at the range.
/// Stored values and backups may be outside, see is_usable().
[[nodiscard]] std::optional<Range> range_of(Id id);
/// A number that `/save-config` takes for a setting with a range. False for everything else.
[[nodiscard]] bool is_in_range(Id id, float number);

/// Salt and hash as text (spec 03a, WebAuthHash).
inline constexpr std::size_t kPasswordHashLength = 96;
/// True for so many hexadecimal digits.
[[nodiscard]] bool is_password_hash(std::string_view text);

/// True for an address as the search for sensors finds it: "a4:c1:38:01:02:03". With upper case the original would
/// never recognize the sensor.
[[nodiscard]] bool is_sensor_address(std::string_view text);

/// True if the text holds a JSON object that can be read from the storage: without the slips that a request may have.
[[nodiscard]] bool is_schedule(std::string_view text);

/// A number as the setting keeps it. A PID floor below 10 degrees is none.
[[nodiscard]] float kept_form(Id id, float value);

/// True if a value from a request, a backup or the storage can be used, see SettingsDeviations::backup_checked,
/// senseless_refused, filter_factor_checked, sensor_address_checked, schedule_checked and long_schedule_refused. Our
/// own settings are always checked. The type must be that of the setting.
[[nodiscard]] bool is_usable(Id id, const Value& value, const SettingsDeviations& fixes);

}  // namespace ot3::settings
