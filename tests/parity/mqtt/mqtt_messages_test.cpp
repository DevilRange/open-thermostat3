// 03-mqtt.json: the messages for Home Assistant, compared by keys, types and values.
#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

#include "mqtt_bench.h"
#include "ot3/mqtt_availability.h"
#include "ot3/mqtt_log.h"
#include "ot3/mqtt_state.h"

namespace {

using namespace ot3;
using ot3::json::Value;
using ot3::test::JsonComparison;
using ot3::test::kDevice;
using ot3::test::kMqttOriginal;
using ot3::test::mqtt_vectors;

/// The settings are too large for the stack of a function that has more to do.
std::unique_ptr<settings::Settings> settings_with(const Value& values) {
    auto settings = std::make_unique<settings::Settings>();
    ot3::test::apply(*settings, values);
    return settings;
}

mqtt::Announcer announcer_for(const settings::Settings& settings, const link::BoilerModel& boiler) {
    mqtt::LiveValues live;
    live.boiler = boiler;
    return {kDevice, ot3::test::kOrigin, mqtt::facts_to_announce(settings, live, kMqttOriginal)};
}

/// The first message behind the three climates and the switch.
constexpr std::size_t kFirstSensor = 4;

TEST_CASE("03-mqtt.json: discovery") {
    const Value& rows = mqtt_vectors()["discovery"];
    REQUIRE(rows.size() == 75);
    const auto settings = std::make_unique<settings::Settings>();
    const mqtt::Announcer announcer = announcer_for(*settings, ot3::test::live_after_start().boiler);
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    for (std::size_t i = 0; i < mqtt::kWithdrawals; ++i) {
        const Value& row = rows[1 + i];
        comparison.same_text("withdrawal", row[0].text(), mqtt::withdrawal_topic(i).view());
        comparison.same_text("withdrawal", row[1].text(), "");
    }
    for (std::size_t i = 0; i < mqtt::kAnnouncements; ++i) {
        const Value& row = rows[1 + mqtt::kWithdrawals + i];
        const std::string& topic = row[0].text();
        comparison.same_text("topic", topic, announcer.topic(i).view());
        comparison.same(topic, row[1], json::parse(ot3::test::text_of(announcer.message(i, buffer))));
    }
    for (std::size_t row = 1; row < rows.size(); ++row) {
        CHECK(rows[row][2].number() == 0.0);  // QoS, see mqtt::Broker
        CHECK(rows[row][3].number() == 1.0);  // retained, see the session
    }
    comparison.finish(1640);
}

/// The settings and limits of a case of *discovery_variants*.
link::BoilerModel boiler_of(const std::string& variant) {
    link::BoilerModel boiler = ot3::test::live_after_start().boiler;
    if (variant == "boiler limits not known yet") {
        boiler.ch_upper_c = 0;
        boiler.max_ch_setpoint_c = 0;
    }
    boiler.cooling_supported = variant == "cooling available";
    return boiler;
}

std::size_t index_of(const std::string& object) {
    return object == "ch_auto" ? 0 : object == "dhw" ? 1 : 2;
}

TEST_CASE("03-mqtt.json: discovery_variants") {
    const Value& rows = mqtt_vectors()["discovery_variants"];
    REQUIRE(rows.size() == 31);  // without names of the columns
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    for (std::size_t i = 0; i < 30; ++i) {
        const Value& row = rows[i];
        const std::string place = row[0].text() + " " + row[2].text();
        const auto settings = settings_with(row[1]);
        const mqtt::Announcer announcer = announcer_for(*settings, boiler_of(row[0].text()));
        const Value message = json::parse(ot3::test::text_of(announcer.message(index_of(row[2].text()), buffer)));
        for (const auto& [name, value] : row[3].members()) {
            REQUIRE(message.has(name));
            comparison.same(place + "." + name, value, message[name]);
        }
        if (row.size() == 5) {
            const Value sensor = json::parse(ot3::test::text_of(announcer.message(kFirstSensor, buffer)));
            comparison.same(place + " sensor", row[4]["expire_after of the sensors"], sensor["expire_after"]);
        }
    }
    comparison.finish(251);
}

TEST_CASE("03-mqtt.json: discovery_variants, topics without the ID") {
    const Value& row = mqtt_vectors()["discovery_variants"][30];
    const auto settings = settings_with(row[1]);
    const mqtt::Topics topics(kDevice, settings->get<settings::Id::MqttIdTopics>());
    const mqtt::Announcer announcer = announcer_for(*settings, ot3::test::live_after_start().boiler);
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    REQUIRE(row[3].size() == 3);
    comparison.same_text("availability", row[3][0].text(), topics.availability().view());
    comparison.same_text("state", row[3][1].text(), topics.state().view());
    comparison.same_text("schedule", row[3][2].text(), topics.schedule().view());
    REQUIRE(row[4].size() == 1);
    for (std::size_t i = 0; i < mqtt::kAnnouncements; ++i) {
        const Value message = json::parse(ot3::test::text_of(announcer.message(i, buffer)));
        comparison.same_text("~", row[4][0].text(), message["~"].text());
    }
    comparison.finish(3 + static_cast<int>(mqtt::kAnnouncements));
}

TEST_CASE("03-mqtt.json: first_state_messages") {
    const Value& rows = mqtt_vectors()["first_state_messages"];
    REQUIRE(rows.size() == 3);
    const auto settings = std::make_unique<settings::Settings>();
    const mqtt::LiveValues live = ot3::test::live_after_start();
    const mqtt::Topics topics(kDevice, true);
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    comparison.same_text("topic", rows[0][0].text(), topics.state().view());
    comparison.same(
        "state", rows[0][1],
        json::parse(ot3::test::text_of(mqtt::write_state(kDevice, *settings, live, true, kMqttOriginal, buffer))));
    comparison.same_text("topic", rows[1][0].text(), topics.schedule().view());
    comparison.same("schedule", rows[1][1], json::parse(ot3::test::text_of(mqtt::write_schedule(*settings, buffer))));
    comparison.same_text("topic", rows[2][0].text(), topics.availability().view());
    comparison.same("availability", rows[2][1],
                    json::parse(ot3::test::text_of(mqtt::write_availability(
                        mqtt::availability_of(*settings, live, kMqttOriginal), kMqttOriginal, buffer))));
    comparison.finish(100);
}

/// The settings and the values behind a case of *state_differences*. The file gives only the results.
struct StateCase {
    std::string name;
    std::string settings;
    void (*change)(mqtt::LiveValues& live);
};

const std::vector<StateCase>& state_cases() {
    static const std::vector<StateCase> kCases = {
        {"boiler values, room 20.4 by MQTT", R"({"chMode":"heat","tempSource":1})",
         [](mqtt::LiveValues& live) {
             live.room = {.raw_c = 20.4F, .valid = true, .ready = true, .failed = false};
             live.room_filtered_c = 20.38F;
             live.outside_c = 3.5F;
             live.pushed_room = {.selected = true, .connected = true, .temperature_c = 20.4F, .last_seen_s = 0};
         }},
        {"manual mode", R"({"chMode":"manual","manualSetpoint":45})", [](mqtt::LiveValues&) {}},
        {"cool mode", R"({"chMode":"cool"})", [](mqtt::LiveValues&) {}},
        {"hot water off", R"({"dhwMode":"off"})", [](mqtt::LiveValues&) {}},
        {"no answer from the boiler for more than 60 s", "{}",
         [](mqtt::LiveValues& live) {
             live.boiler_lost = true;
             live.uptime_s = 66;
         }},
    };
    return kCases;
}

TEST_CASE("03-mqtt.json: state_differences") {
    const Value& rows = mqtt_vectors()["state_differences"];
    REQUIRE(rows.size() == 1 + state_cases().size());
    CHECK(rows[0][0].text() == "fresh start, nothing received");
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    comparison.same("fresh start", mqtt_vectors()["first_state_messages"][0][1], rows[0][1]);
    for (std::size_t i = 0; i < state_cases().size(); ++i) {
        const StateCase& state = state_cases()[i];
        const Value& row = rows[i + 1];
        REQUIRE(row[0].text() == state.name);
        mqtt::LiveValues live = ot3::test::live_after_start();
        ot3::test::set_boiler_values(live);
        state.change(live);
        const auto settings = settings_with(json::parse(state.settings));
        const Value message =
            json::parse(ot3::test::text_of(mqtt::write_state(kDevice, *settings, live, true, kMqttOriginal, buffer)));
        comparison.same(state.name, ot3::test::with_changes(rows[0][1], row[1]), message);
    }
    comparison.finish(6 * 85);
}

TEST_CASE("03-mqtt.json: availability") {
    const Value& rows = mqtt_vectors()["availability"];
    REQUIRE(rows.size() == 5);
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const std::string& name = rows[row][0].text();
        const auto settings = settings_with(rows[row][1]);
        mqtt::LiveValues live = ot3::test::live_after_start();
        const mqtt::SourceReport received{
            .selected = true, .connected = true, .temperature_c = 20.0F, .last_seen_s = 0};
        if (name == "room value only" || name == "both") {
            live.pushed_room = received;
        }
        if (name == "outside value only" || name == "both") {
            live.pushed_outside = received;
        }
        const Value message = json::parse(ot3::test::text_of(
            mqtt::write_availability(mqtt::availability_of(*settings, live, kMqttOriginal), kMqttOriginal, buffer)));
        CHECK(message.members().size() == mqtt::kGroups - 1);  // without that of B51
        for (const auto& [key, value] : message.members()) {
            bool is_online = false;
            for (const Value& online : rows[row][2].items()) {
                is_online = is_online || online.text() == key;
            }
            comparison.same_text(name + " " + key, is_online ? "online" : "offline", value.text());
        }
        for (const Value& online : rows[row][2].items()) {
            CHECK(message.has(online.text()));
        }
    }
    comparison.finish(4 * 11);
}

TEST_CASE("03-mqtt.json: fault_flags") {
    const Value& rows = mqtt_vectors()["fault_flags"];
    REQUIRE(rows.size() == 10);
    const auto settings = std::make_unique<settings::Settings>();
    mqtt::LiveValues live = ot3::test::live_after_start();
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        live.boiler.fault_flags = rows[row][0].integer<std::uint8_t>();
        const Value message = ot3::json::parse(ot3::test::text_of(
            mqtt::write_state(ot3::test::kDevice, *settings, live, false, ot3::test::kMqttOriginal, buffer)));
        comparison.same("faults " + std::to_string(live.boiler.fault_flags), rows[row][1], message["FaultFlags"]);
    }
    comparison.finish(9);
}

TEST_CASE("03-mqtt.json: log_formats") {
    const Value& group = mqtt_vectors()["log_formats"];
    std::vector<link::TrafficEntry> entries;
    for (const Value& word : group["words"].items()) {
        entries.push_back(
            {.word = ot3::test::hexadecimal(word[0].text().substr(2)), .from_boiler = word[1].text() == "boiler"});
    }
    REQUIRE(entries.size() == 5);
    REQUIRE(group["rows"].size() == 7);
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    for (std::size_t row = 1; row < group["rows"].size(); ++row) {
        const Value& expected = group["rows"][row];
        std::uint32_t time_ms = expected[1].integer<std::uint32_t>();
        for (link::TrafficEntry& entry : entries) {
            entry.time_ms = time_ms++;
        }
        const mqtt::LogFormat format = mqtt::log_format(expected[0].integer<std::uint8_t>());
        comparison.same_text("format " + std::to_string(row - 1), expected[2].text(),
                             ot3::test::text_of(mqtt::write_log(format, entries, false, buffer)));
    }
    comparison.finish(6);
}

// The original writes the last character of a long line behind its own memory and restarts (B20). Ours has the room.
TEST_CASE("03-mqtt.json: log_format_3_overflow") {
    const Value& rows = mqtt_vectors()["log_format_3_overflow"];
    REQUIRE(rows.size() == 11);
    ot3::test::MessageBuffer buffer{};
    JsonComparison comparison;
    int crashes = 0;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const std::string time = std::to_string(rows[row][1].integer<std::uint32_t>());
        const bool original_restarts = rows[row][2].text().starts_with("STACK CHECK FAILS");
        crashes += original_restarts ? 1 : 0;
        const link::TrafficEntry entry{
            .time_ms = rows[row][1].integer<std::uint32_t>(), .word = 0x80190000, .from_boiler = true};
        comparison.same_text(
            time, original_restarts ? time + " B80190000" : rows[row][2].text(),
            ot3::test::text_of(mqtt::write_log(mqtt::LogFormat::LinesWithTime, {&entry, 1}, false, buffer)));
    }
    CHECK(crashes == 6);
    comparison.finish(10);
}

}  // namespace
