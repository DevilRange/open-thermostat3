#pragma once

#include <bitset>
#include <string_view>

#include "ot3/not_taken.h"
#include "ot3/settings.h"
#include "ot3/settings_deviations.h"
#include "ot3/settings_refusal.h"

/// The other requests that change settings (spec 03a, 4.7 and 4.9). `text` is the JSON object that was sent.
namespace ot3::settings {

struct ScheduleOutcome {
    Refusal refusal = Refusal::None;
    NotTaken not_taken;  ///< everything else was taken
};
/// `/save-max-mod-level`: needs both fields.
[[nodiscard]] Refusal save_max_modulation(Settings& settings, std::string_view text, const SettingsDeviations& fixes);
/// `/save-member-id`
[[nodiscard]] Refusal save_member_id(Settings& settings, std::string_view text, const SettingsDeviations& fixes);
/// `/save-sensor-config`: an unknown source changes nothing and is not refused. For the Bluetooth sensor without an
/// address see SettingsDeviations::sensor_address_kept.
[[nodiscard]] Refusal save_sensor_config(Settings& settings, std::string_view text, const SettingsDeviations& fixes);
/// `/save-schedule`: zone number and rule only together; the schedule is an object or a text that holds one, see
/// SettingsDeviations::schedule_checked. A text is stored as it reads, every other value as JSON text.
[[nodiscard]] ScheduleOutcome save_schedule(Settings& settings, std::string_view text, const SettingsDeviations& fixes);

struct RestoreOutcome {
    Refusal refusal = Refusal::None;
    /// Not taken over although the backup has a value, see SettingsDeviations::backup_checked.
    std::bitset<kCount> skipped;
    /// The backup leaves the login switched on, but there is no password hash that could be used.
    bool page_is_open = false;
};

/// `/upload-config`: a backup file or any part of one. Unknown keys and `null` are ignored.
[[nodiscard]] RestoreOutcome restore_backup(Settings& settings, std::string_view text, const SettingsDeviations& fixes);

[[nodiscard]] bool is_heating_mode(std::string_view mode);
[[nodiscard]] bool is_hot_water_mode(std::string_view mode);
/// `off`, `heat`, `manual` or `cool`, from every channel. False for any other text; then nothing changes.
bool set_heating_mode(Settings& settings, std::string_view mode);
/// `off` or `water`.
bool set_hot_water_mode(Settings& settings, std::string_view mode);

}  // namespace ot3::settings
