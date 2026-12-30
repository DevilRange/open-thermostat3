#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "json.h"
#include "ot3/deviations.h"
#include "ot3/mqtt_broker.h"
#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_deviations.h"
#include "ot3/mqtt_discovery.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_topics.h"
#include "ot3/schedule_deviations.h"
#include "ot3/settings.h"
#include "ot3/settings_deviations.h"
#include "vectors.h"

namespace ot3::test {

/// The device of the recorded runs.
inline const mqtt::DeviceId kDevice{mqtt::MacAddress{0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6}};
inline const mqtt::Recipient kRecipient{.id = kDevice, .hold = schedule::HoldMode::Off};
inline constexpr mqtt::Origin kOrigin{.name = "DIYLESS", .url = "https://diyless.com", .version = "3.0.0"};

/// Every fix off, also those that are added later: the structs consist of nothing but bools.
inline constexpr mqtt::MqttDeviations kMqttOriginal =
    std::bit_cast<mqtt::MqttDeviations>(std::array<bool, sizeof(mqtt::MqttDeviations)>{});
inline constexpr settings::SettingsDeviations kSettingsOriginal =
    std::bit_cast<settings::SettingsDeviations>(std::array<bool, sizeof(settings::SettingsDeviations)>{});
inline constexpr mqtt::CommandFixes kCommandsOriginal = {
    .mqtt = kMqttOriginal,
    .settings = kSettingsOriginal,
    .schedule = std::bit_cast<schedule::ScheduleDeviations>(std::array<bool, sizeof(schedule::ScheduleDeviations)>{}),
};
inline constexpr Deviations kLinkOriginal = std::bit_cast<Deviations>(std::array<bool, sizeof(Deviations)>{});

/// Stores a new room setpoint, which schedule::RoomSchedule does in the thermostat.
inline void carry_out(const mqtt::Order& order, settings::Settings& settings) {
    if (order.kind == mqtt::Order::Kind::RoomSetpoint) {
        settings.set<settings::Id::RoomSp>(order.temperature_c);
    }
}

/// The file 03-mqtt.json, read once.
const json::Value& mqtt_vectors();

/// Compares JSON values by keys, types and values, and counts the comparisons, so that an empty file cannot pass.
/// The order of the keys does not count.
class JsonComparison {
public:
    void same(const std::string& place, const json::Value& expected, const json::Value& actual);
    void same_text(const std::string& place, std::string_view expected, std::string_view actual);
    /// Ends the test: this many single values have to have been compared.
    void finish(int expected_count) const;

private:
    void same_members(const std::string& place, const json::Value& expected, const json::Value& actual);

    int count_ = 0;
};

/// An object with some members replaced.
json::Value with_changes(const json::Value& object, const json::Value& changes);

/// Writes the settings of an object with the original's keys.
void apply(settings::Settings& settings, const json::Value& values);
/// The value of a setting as in the vector files.
json::Value value_of(const settings::Settings& settings, settings::Id id);

/// What the original had in the recorded runs before anything was received: the limits of the boiler, nothing else.
mqtt::LiveValues live_after_start();
/// The values of the cases of *state_differences* in which the boiler answers.
void set_boiler_values(mqtt::LiveValues& live);

/// Keeps what is sent.
class RecordingBroker final : public mqtt::Broker {
public:
    struct Sent {
        std::string topic;
        std::string payload;
        bool retained;
    };

    [[nodiscard]] bool publish(const mqtt::Message& message) override {
        sent.push_back({std::string(message.topic), std::string(message.payload), message.retained});
        return accepts;
    }
    void subscribe(std::string_view filter) override { subscribed.emplace_back(filter); }
    void report_too_long(std::string_view topic) override {
        throw std::runtime_error("too long: " + std::string(topic));
    }

    bool accepts = true;
    std::vector<Sent> sent;
    std::vector<std::string> subscribed;
};

/// The text of a message that has to have fitted.
std::string text_of(const std::optional<std::string_view>& message);

using MessageBuffer = std::array<char, mqtt::kMessageBuffer>;

}  // namespace ot3::test
