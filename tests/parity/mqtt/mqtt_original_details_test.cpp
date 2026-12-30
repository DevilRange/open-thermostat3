// 03-mqtt.json: rules of single keys and commands of the original that the recorded messages alone do not show.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mqtt_bench.h"
#include "ot3/mqtt_availability.h"
#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_state.h"

namespace {

using namespace ot3;
using ot3::json::Value;
using ot3::test::JsonComparison;
using ot3::test::kDevice;
using ot3::test::kMqttOriginal;
using ot3::test::kSettingsOriginal;
using ot3::test::mqtt_vectors;

/// The settings are too large for the stack of a function that has more to do.
std::unique_ptr<settings::Settings> settings_with(const Value& values) {
    auto settings = std::make_unique<settings::Settings>();
    ot3::test::apply(*settings, values);
    return settings;
}

std::string state_text(const settings::Settings& settings, const mqtt::LiveValues& live) {
    ot3::test::MessageBuffer buffer{};
    return ot3::test::text_of(mqtt::write_state(kDevice, settings, live, true, kMqttOriginal, buffer));
}

/// The value of a member as it is written: a comparison of numbers does not see how many digits were sent.
std::string raw_member(const std::string& message, const std::string& name) {
    const std::string start = "\"" + name + "\":";
    const std::size_t place = message.find(start);
    REQUIRE(place != std::string::npos);
    const std::size_t first = place + start.size();
    return message.substr(first, message.find_first_of(",}", first) - first);
}

mqtt::Order send(settings::Settings& settings, const mqtt::Recipient& recipient, const std::string& topic,
                 std::string_view payload) {
    const mqtt::Order order =
        mqtt::take_message(settings, recipient, {topic, payload, false}, {}, ot3::test::kCommandsOriginal);
    ot3::test::carry_out(order, settings);
    return order;
}

constexpr std::string_view kProperties = "/cmnd/things/thermostat/properties";

std::string topic_of(std::string_view base, std::string_view command) {
    return std::string(base) + std::string(kProperties) + std::string(command);
}

constexpr std::string_view kWithId = "diyless_thermostat_A1B2C3D4E5F6";
constexpr std::string_view kWithoutId = "diyless_thermostat";

TEST_CASE("03-mqtt.json: commands_texts_and_rounding") {
    const Value& rows = mqtt_vectors()["commands_texts_and_rounding"];
    REQUIRE(rows.size() == 28);
    JsonComparison comparison;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const std::string place = rows[row][0].text() + " " + rows[row][1].text();
        const auto settings = settings_with(rows[row][2]);
        const auto expected = settings_with(rows[row][2]);
        ot3::test::apply(*expected, rows[row][3]);
        static_cast<void>(
            send(*settings, ot3::test::kRecipient, topic_of(kWithId, rows[row][0].text()), rows[row][1].text()));
        for (std::size_t i = 0; i < settings::kCount; ++i) {
            const auto id = static_cast<settings::Id>(i);
            comparison.same(place + " " + std::string(settings::kTable[i].key), ot3::test::value_of(*expected, id),
                            ot3::test::value_of(*settings, id));
        }
    }
    comparison.finish(27 * static_cast<int>(settings::kCount));
}

TEST_CASE("03-mqtt.json: received_room_values") {
    const Value& rows = mqtt_vectors()["received_room_values"];
    REQUIRE(rows.size() == 6);
    JsonComparison comparison;
    const auto settings = std::make_unique<settings::Settings>();
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const mqtt::Order order =
            send(*settings, ot3::test::kRecipient, topic_of(kWithId, "/temperature"), rows[row][0].text());
        const bool is_taken = order.kind == mqtt::Order::Kind::RoomTemperature;
        comparison.same(rows[row][0].text(), rows[row][1],
                        is_taken ? Value(static_cast<double>(order.temperature_c)) : Value());
    }
    comparison.finish(5);
}

/// A command that changes something in the settings of settings_before_command().
struct Command {
    std::string_view name;
    std::string_view payload;
};
constexpr std::array kCommands = {
    Command{"mode", "heat"},
    Command{"mode_manual", "heat"},
    Command{"targetTemperature", "17"},
    Command{"targetTemperature_manual", "44"},
    Command{"DHWMode", "heat"},
    Command{"DHWSetpoint", "41"},
    Command{"chmax", "51"},
    Command{"max_modulation", "33"},
    Command{"tempSource", "0"},
    Command{"config", R"({"chMin":33})"},
    Command{"schedule", R"({"skd":{"tu":[]}})"},
    Command{"temperature", "19"},
    Command{"outside_temperature", "3"},
    Command{"btnDisplayOn", "x"},
    Command{"btnDisplayDimOn", "x"},
    Command{"btnDisplayOff", "x"},
};

/// The commands that do something when they arrive on this topic.
Value heard(std::string_view base, bool with_id, const mqtt::Recipient& recipient) {
    std::vector<Value> names;
    for (const Command& command : kCommands) {
        const auto settings = std::make_unique<settings::Settings>();
        ot3::test::apply(*settings, json::parse(R"({"chMode":"off","dhwMode":"off","tempSource":1})"));
        settings->set<settings::Id::MqttIdTopics>(with_id);
        const std::uint32_t before = settings->revision();
        const std::string topic = topic_of(base, "/") + std::string(command.name);
        const mqtt::Order order = send(*settings, recipient, topic, command.payload);
        if (order.kind != mqtt::Order::Kind::None || settings->revision() != before) {
            names.emplace_back(std::string(command.name));
        }
    }
    return Value(std::move(names));
}

TEST_CASE("03-mqtt.json: commands_after_a_change_of_the_topics") {
    struct Step {
        std::string_view name;
        bool with_id;
        /// The first pass of a running schedule takes the setting as it finds it: after a change before that pass the
        /// topic stays the one of the start.
        bool schedule_had_id;
    };
    constexpr std::array kSteps = {
        Step{"connected, schedule off", true, true},
        Step{"mqttUseUniqueTopics off, connected again, schedule off", false, true},
        Step{"then the schedule switched on for the first time since the start", false, true},
        Step{"connected, schedule on", true, true},
        Step{"mqttUseUniqueTopics off, connected again, schedule on", false, false},
    };
    const Value& rows = mqtt_vectors()["commands_after_a_change_of_the_topics"];
    REQUIRE(rows.size() == 1 + kSteps.size());
    JsonComparison comparison;
    for (std::size_t i = 0; i < kSteps.size(); ++i) {
        const Step& step = kSteps[i];
        const Value& row = rows[i + 1];
        REQUIRE(row[0].text() == step.name);
        const mqtt::Recipient recipient{.id = kDevice,
                                        .had_id_at_start = true,
                                        .schedule_had_id = step.schedule_had_id,
                                        .hold = schedule::HoldMode::Off};
        comparison.same(row[0].text() + ", with the ID", row[1], heard(kWithId, step.with_id, recipient));
        comparison.same(row[0].text() + ", without it", row[2], heard(kWithoutId, step.with_id, recipient));
    }
    comparison.finish(5 * static_cast<int>(kCommands.size()));
}

TEST_CASE("03-mqtt.json: action") {
    const Value& rows = mqtt_vectors()["action"];
    REQUIRE(rows.size() == 31);
    JsonComparison comparison;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const Value& columns = rows[row];
        const auto settings = std::make_unique<settings::Settings>();
        REQUIRE(settings->set(settings::Id::ChMode, std::string_view(columns[0].text())));
        mqtt::LiveValues live = ot3::test::live_after_start();
        live.boiler.ch_active = columns[1].number() != 0.0;
        live.boiler.flame = columns[2].number() != 0.0;
        live.boiler.cooling_active = columns[3].number() != 0.0;
        live.cooling_requested = columns[4].number() != 0.0;
        const Value message = json::parse(state_text(*settings, live));
        const std::string place = columns[0].text() + ", row " + std::to_string(row);
        comparison.same_text(place, columns[5].text(), message["action"].text());
        comparison.same_text(place, columns[5].text(), message["action_manual"].text());
    }
    comparison.finish(2 * 30);
}

TEST_CASE("03-mqtt.json: room_temperature") {
    const Value& rows = mqtt_vectors()["room_temperature"];
    REQUIRE(rows.size() == 7);
    JsonComparison comparison;
    const auto settings = std::make_unique<settings::Settings>();
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const Value& columns = rows[row];
        mqtt::LiveValues live = ot3::test::live_after_start();
        live.room = {.raw_c = static_cast<float>(columns[2].number()),
                     .valid = true,
                     .ready = columns[0].number() != 0.0,
                     .failed = columns[1].number() != 0.0};
        live.room_filtered_c = static_cast<float>(columns[3].number());
        const Value message = json::parse(state_text(*settings, live));
        const auto member = [&](std::string_view name) {
            return message.has(name) ? message[name] : Value(std::string("<absent>"));
        };
        const std::string place = "row " + std::to_string(row);
        comparison.same(place + " temperature", columns[4], member("temperature"));
        comparison.same(place + " temperatureRaw", columns[5], member("temperatureRaw"));
    }
    comparison.finish(2 * 6);
}

TEST_CASE("03-mqtt.json: number_texts") {
    const Value& rows = mqtt_vectors()["number_texts"];
    REQUIRE(rows.size() == 20);
    JsonComparison comparison;
    const auto settings = std::make_unique<settings::Settings>();
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const std::string& bits = rows[row][0].text();
        mqtt::LiveValues live = ot3::test::live_after_start();
        live.boiler.flow_c.value = std::bit_cast<float>(ot3::test::hexadecimal(std::string_view(bits).substr(2)));
        live.boiler.flow_c.state = link::ValueState::Valid;
        const std::string message = state_text(*settings, live);
        comparison.same_text(bits, rows[row][1].text(), raw_member(message, "CHTemperature"));
        comparison.same_text(bits, "\"" + rows[row][2].text() + "\"", raw_member(message, "temperature_manual"));
    }
    comparison.finish(2 * 19);
}

/// The live values behind a case of *sources*. The file gives only the settings and the results.
struct SourceCase {
    std::string_view name;
    void (*change)(mqtt::LiveValues& live);
};

/// The room value that is in use, with the filter behind it.
void use_in_room(mqtt::LiveValues& live, float value_c) {
    live.room = {.raw_c = value_c, .valid = true, .ready = true, .failed = false};
    live.room_filtered_c = 19.7F;
}

constexpr mqtt::SourceReport kWaiting{
    .selected = true, .connected = false, .temperature_c = mqtt::kNoTemperature, .last_seen_s = {}};

constexpr std::array kSourceCases = {
    SourceCase{"room by MQTT, nothing received", [](mqtt::LiveValues& live) { live.pushed_room = kWaiting; }},
    SourceCase{"room by MQTT, received",
               [](mqtt::LiveValues& live) {
                   use_in_room(live, 20.4F);
                   live.pushed_room = {.selected = true, .connected = true, .temperature_c = 20.4F, .last_seen_s = 0};
               }},
    SourceCase{"room by MQTT, received 121 s ago",
               [](mqtt::LiveValues& live) {
                   use_in_room(live, 20.4F);
                   live.room.failed = true;
                   live.pushed_room = {
                       .selected = true, .connected = false, .temperature_c = 20.4F, .last_seen_s = 121};
               }},
    SourceCase{"room by MQTT received, then built-in sensor chosen",
               [](mqtt::LiveValues& live) {
                   use_in_room(live, 21.3F);
                   live.pushed_room = {.selected = false, .connected = true, .temperature_c = 20.4F, .last_seen_s = 0};
                   live.builtin = {.selected = true, .connected = true, .temperature_c = 21.3F, .last_seen_s = {}};
                   live.builtin_c = 21.3F;
               }},
    SourceCase{"outside by MQTT, nothing received", [](mqtt::LiveValues& live) { live.pushed_outside = kWaiting; }},
    SourceCase{"outside by MQTT, received",
               [](mqtt::LiveValues& live) {
                   live.pushed_outside = {.selected = true, .connected = true, .temperature_c = 5.0F, .last_seen_s = 0};
               }},
    SourceCase{"outside by MQTT, received 121 s ago",
               [](mqtt::LiveValues& live) {
                   live.pushed_outside = {
                       .selected = true, .connected = false, .temperature_c = 5.0F, .last_seen_s = 121};
               }},
    SourceCase{"built-in sensor chosen, no reading", [](mqtt::LiveValues& live) { live.builtin = kWaiting; }},
    SourceCase{"built-in sensor chosen, reading",
               [](mqtt::LiveValues& live) {
                   use_in_room(live, 21.3F);
                   live.builtin = {.selected = true, .connected = true, .temperature_c = 21.3F, .last_seen_s = {}};
                   live.builtin_c = 21.3F;
               }},
    SourceCase{"built-in sensor not chosen, reading",
               [](mqtt::LiveValues& live) {
                   live.pushed_room = kWaiting;
                   live.builtin = {.selected = false, .connected = true, .temperature_c = 21.3F, .last_seen_s = {}};
                   live.builtin_c = 21.3F;
               }},
    SourceCase{"wired sensor chosen, no reading", [](mqtt::LiveValues& live) { live.wired = kWaiting; }},
    SourceCase{"wired sensor chosen, reading",
               [](mqtt::LiveValues& live) {
                   live.wired = {.selected = true, .connected = true, .temperature_c = 18.9F, .last_seen_s = 0};
                   live.wired_c = 18.9F;
               }},
    SourceCase{"wired sensor not chosen, reading",
               [](mqtt::LiveValues& live) {
                   live.builtin = kWaiting;
                   live.wired = {.selected = false, .connected = true, .temperature_c = 18.9F, .last_seen_s = 0};
                   live.wired_c = 18.9F;
               }},
    SourceCase{"Bluetooth chosen, nothing received",
               [](mqtt::LiveValues& live) {
                   live.bluetooth = mqtt::kNoBluetooth;
                   live.bluetooth->battery_percent = 77;
                   live.bluetooth->temperature_c = 20.4F;
                   live.bluetooth->last_seen_s = 121;
               }},
    SourceCase{"DIYLESS service chosen, nothing received", [](mqtt::LiveValues& live) { live.diyless = kWaiting; }},
    SourceCase{"WeatherAPI chosen, nothing received", [](mqtt::LiveValues& live) { live.weather_api = kWaiting; }},
    SourceCase{"OpenWeatherMap chosen, nothing received",
               [](mqtt::LiveValues& live) { live.open_weather_map = kWaiting; }},
};

TEST_CASE("03-mqtt.json: sources") {
    const Value& rows = mqtt_vectors()["sources"];
    REQUIRE(rows.size() == 1 + kSourceCases.size());
    JsonComparison comparison;
    ot3::test::MessageBuffer buffer{};
    for (std::size_t i = 0; i < kSourceCases.size(); ++i) {
        const Value& row = rows[i + 1];
        const std::string& place = row[0].text();
        REQUIRE(place == kSourceCases[i].name);
        const auto settings = settings_with(row[1]);
        mqtt::LiveValues live = ot3::test::live_after_start();
        kSourceCases[i].change(live);
        const Value message = json::parse(state_text(*settings, live));
        for (const auto& [name, value] : row[2].members()) {
            REQUIRE(message.has(name));
            comparison.same(place + "." + name, value, message[name]);
        }
        const Value available = json::parse(ot3::test::text_of(
            mqtt::write_availability(mqtt::availability_of(*settings, live, kMqttOriginal), kMqttOriginal, buffer)));
        std::vector<Value> online;
        for (const auto& [name, value] : available.members()) {
            if (name.ends_with("Sensor") && value.text() == "online") {
                online.emplace_back(name);
            }
        }
        comparison.same(place + ", online", row[3], Value(std::move(online)));
    }
    comparison.finish(144);
}

TEST_CASE("03-mqtt.json: whole_numbers") {
    const Value& rows = mqtt_vectors()["whole_numbers"];
    REQUIRE(rows.size() == 17);
    JsonComparison comparison;
    const auto settings = std::make_unique<settings::Settings>();
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const std::string& name = rows[row][0].text();
        const auto bits = rows[row][1].integer<std::uint16_t>();
        mqtt::LiveValues live = ot3::test::live_after_start();
        if (name == "chBoilerUpper") {
            live.boiler.ch_upper_c = static_cast<std::uint8_t>(bits);
        } else if (name == "chBoilerMax") {
            live.boiler.max_ch_setpoint_c = static_cast<std::uint8_t>(bits);
        } else if (name == "ambLight") {
            live.display.ambient_light = bits;
        } else if (name == "FaultCode") {
            live.boiler.oem_fault = static_cast<std::uint8_t>(bits);
        } else {
            REQUIRE(name == "ExhaustTemp");
            live.boiler.exhaust_c = std::bit_cast<std::int16_t>(bits);
        }
        comparison.same(name + " " + std::to_string(bits), rows[row][2],
                        json::parse(state_text(*settings, live))[name]);
    }
    comparison.finish(16);
}

}  // namespace
