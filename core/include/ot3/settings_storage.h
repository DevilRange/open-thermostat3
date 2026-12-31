#pragma once

#include <bitset>
#include <cstdint>
#include <optional>

#include "ot3/settings.h"
#include "ot3/settings_deviations.h"
#include "ot3/storage.h"

/// Settings in the flash storage, in the form of the original, so that an existing thermostat keeps them
/// (spec 03a, 4.1 and 4.2). The namespace of the original is `ot-thermostat`. Our settings are stored in the same form,
/// but apart from it, see StoragePair.
namespace ot3::settings {

/// Reads all settings at the start, after the changes for data of older versions. A setting whose entry is missing or
/// has another type or size keeps its default, see also SettingsDeviations::stored_values_checked and put_right().
/// Returns the settings whose entry is there but cannot be used, for the log. Three do not get their default then: hot
/// water is off and the time zone acts as UTC, as in the original, and a room setpoint outside its limits gets the
/// nearest one (docs/design-decisions.md, 59).
[[nodiscard]] std::bitset<kCount> load_settings(Settings& settings, const StoragePair& storage,
                                                const SettingsDeviations& fixes);

/// True only if the storage says for certain that nobody has heated with this thermostat: nothing was ever stored for
/// the mode, the algorithm, Kp, Ki, CH min, CH max, the PID floor and the schedule, not even a value that cannot be
/// used. The mode is "off" until somebody changes it, and a change is stored. False if a place is not open or cannot be
/// read: a fault of the flash must not change the heating of somebody who uses it (docs/design-decisions.md, 89).
[[nodiscard]] bool has_never_heated(const StoragePair& storage);

/// Writes a setting without the delay of the Saver, because something else that is stored relies on it. False if the
/// storage refuses it; then it is one of Settings::not_stored(), and the Saver tries it too.
[[nodiscard]] bool save_at_once(Id id, Settings& settings, const StoragePair& storage);
/// The same only if the storage does not have the value in use: it was changed since, or refused.
[[nodiscard]] bool save_if_changed(Id id, Settings& settings, const StoragePair& storage);

/// Writes changed settings 5 s after the first change, in an order in which the power can go at any time: a new PID
/// floor before CH min, a password before its switch, "off" before the limits that a reset takes away.
class Saver {
public:
    /// Call it in every pass of the main loop. Returns the settings that could not be written this time, for the log.
    [[nodiscard]] std::bitset<kCount> pass(Settings& settings, const StoragePair& storage, std::uint32_t now_ms,
                                           const SettingsDeviations& fixes);

    /// Call it before every restart that was asked for, see SettingsDeviations::saved_before_restart. Returns the same
    /// as pass().
    [[nodiscard]] std::bitset<kCount> before_restart(Settings& settings, const StoragePair& storage,
                                                     const SettingsDeviations& fixes);

private:
    [[nodiscard]] std::bitset<kCount> save(std::bitset<kCount> wanted, Settings& settings, const StoragePair& storage,
                                           const SettingsDeviations& fixes);

    std::optional<std::uint32_t> first_change_ms_;
    std::uint32_t last_try_ms_ = 0;  ///< counts while the storage has refused something
};

}  // namespace ot3::settings
