#pragma once

#include <string>
#include <string_view>

#include "mqtt_fixes.h"
#include "ot3/mqtt_commands.h"

namespace ot3::test {

/// A thermostat that gets commands. Every fix of the messages is off unless the test chooses otherwise.
struct CommandBench {
    mqtt::Order send(const std::string& name, std::string_view payload) {
        const mqtt::Topics topics(recipient.id, settings.get<settings::Id::MqttIdTopics>());
        const mqtt::Order order = take({.topic = topics.command(name).view(), .payload = payload, .retained = false});
        carry_out(order, settings);
        return order;
    }
    mqtt::Order take(const mqtt::Received& message) {
        return mqtt::take_message(settings, recipient, message, boiler,
                                  {.mqtt = fixes, .settings = settings_fixes, .schedule = schedule_fixes});
    }

    mqtt::Recipient recipient{.id = mqtt::DeviceId(mqtt::MacAddress{1, 2, 3, 4, 5, 6}),
                              .hold = schedule::HoldMode::Off};
    settings::Settings settings;
    link::BoilerModel boiler;
    settings::SettingsDeviations settings_fixes;
    schedule::ScheduleDeviations schedule_fixes;
    mqtt::MqttDeviations fixes = kMqttOriginal;
};

}  // namespace ot3::test
