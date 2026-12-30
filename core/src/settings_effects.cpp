#include "ot3/settings_effects.h"

#include <algorithm>
#include <cstdint>

#include "ot3/room_limits.h"
#include "ot3/settings_checks.h"

namespace ot3::settings {

namespace {

/// The start has limited the setpoint in use, and since then somebody has changed the limits: the stored one could be
/// within them now and come back at the next start.
bool is_other_one_stored(const Settings& settings) {
    return settings.is_unset(Id::RoomSp) && are_room_limits_changed(settings);
}

}  // namespace

void put_right(Settings& settings, const SettingsDeviations& fixes) {
    if (fixes.setpoint_follows_limits) {
        const float room_c = settings.get<Id::RoomSp>();
        const float kept_c = kept_within_room_limits(settings, room_c);
        if (kept_c != room_c || is_other_one_stored(settings)) {
            settings.set<Id::RoomSp>(kept_c);
        }
    }
}

bool login_is_on(const Settings& settings, const SettingsDeviations& fixes) {
    return settings.get<Id::WebAuthEn>() &&
           (!fixes.backup_checked || is_password_hash(settings.get<Id::WebAuthHash>()));
}

std::uint32_t mqtt_timeout_ms(const Settings& settings, const SettingsDeviations& fixes) {
    constexpr std::uint32_t kOfTheOriginal = 10000;
    // The default 200 stands in every thermostat and would cut off slow brokers.
    constexpr std::int32_t kTooShort = 1000;
    constexpr std::int32_t kLongest = 60000;
    const std::int32_t wanted = settings.get<Id::MqttTimeout>();
    return fixes.mqtt_timeout_used && wanted > kTooShort ? static_cast<std::uint32_t>(std::min(wanted, kLongest))
                                                         : kOfTheOriginal;
}

}  // namespace ot3::settings
