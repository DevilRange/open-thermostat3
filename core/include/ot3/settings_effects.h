#pragma once

#include <cstdint>

#include "ot3/settings.h"
#include "ot3/settings_deviations.h"

/// Settings that act in another way than they are stored, or on other settings.
namespace ot3::settings {

/// Brings the room setpoint within its limits, see SettingsDeviations::setpoint_follows_limits. The only place that
/// does this to a setpoint that will be stored: save_config and restore_backup call it themselves; call it after every
/// other change of RoomSp or its limits, for example by MQTT or the console, and nowhere else. load_settings() limits
/// only the value in use. A manual setpoint above the highest flow stays; the control limits the flow (FlowLimits).
void put_right(Settings& settings, const SettingsDeviations& fixes);

/// True if the web page asks for a password, see SettingsDeviations::backup_checked.
[[nodiscard]] bool login_is_on(const Settings& settings, const SettingsDeviations& fixes);

/// How long to wait for the MQTT broker, see SettingsDeviations::mqtt_timeout_used.
[[nodiscard]] std::uint32_t mqtt_timeout_ms(const Settings& settings, const SettingsDeviations& fixes);

}  // namespace ot3::settings
