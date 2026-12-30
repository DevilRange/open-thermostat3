#pragma once

#include <array>
#include <bit>

#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_deviations.h"
#include "ot3/schedule_deviations.h"
#include "ot3/settings_deviations.h"

namespace ot3::test {

/// Every fix of the messages off, also those that are added later: the struct consists of nothing but bools.
inline constexpr mqtt::MqttDeviations kMqttOriginal =
    std::bit_cast<mqtt::MqttDeviations>(std::array<bool, sizeof(mqtt::MqttDeviations)>{});

/// The same for the settings: `config` and `schedule` change them.
inline constexpr settings::SettingsDeviations kSettingsOriginal =
    std::bit_cast<settings::SettingsDeviations>(std::array<bool, sizeof(settings::SettingsDeviations)>{});

/// The same for the hold.
inline constexpr schedule::ScheduleDeviations kScheduleOriginal =
    std::bit_cast<schedule::ScheduleDeviations>(std::array<bool, sizeof(schedule::ScheduleDeviations)>{});

/// Stores a new room setpoint, which schedule::RoomSchedule does in the thermostat.
inline void carry_out(const mqtt::Order& order, settings::Settings& settings) {
    if (order.kind == mqtt::Order::Kind::RoomSetpoint) {
        settings.set<settings::Id::RoomSp>(order.temperature_c);
    }
}

/// Only this fix on.
constexpr mqtt::MqttDeviations only(bool mqtt::MqttDeviations::* fix) {
    mqtt::MqttDeviations fixes = kMqttOriginal;
    fixes.*fix = true;
    return fixes;
}

}  // namespace ot3::test
