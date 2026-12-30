#include "ot3/mqtt_discovery.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <set>
#include <span>
#include <string>

#include "json.h"
#include "mqtt_fixes.h"
#include "ot3/mqtt_availability.h"
#include "ot3/mqtt_state.h"

namespace {

using namespace ot3::mqtt;
using ot3::json::Value;
using ot3::settings::Id;
using ot3::test::kMqttOriginal;
using ot3::test::only;

struct Bench {
    Announcer announcer() const { return {id, origin, facts_to_announce(settings, live, fixes)}; }
    Value message(std::size_t index) {
        const auto text = announcer().message(index, buffer);
        REQUIRE(text.has_value());
        return ot3::json::parse(std::string(*text));
    }

    DeviceId id{MacAddress{1, 2, 3, 4, 5, 6}};
    Origin origin{.name = "Somebody", .url = "https://example.org/x", .version = "9.8.7"};
    ot3::settings::Settings settings;
    LiveValues live;
    MqttDeviations fixes = kMqttOriginal;
    std::array<char, 2048> buffer{};
};

constexpr std::size_t kRoom = 0;
constexpr std::size_t kHotWater = 1;
constexpr std::size_t kManual = 2;
constexpr std::size_t kSwitch = 3;
constexpr std::size_t kFirstSensor = 4;
constexpr std::size_t kFirstButton = 68;

/// The key in `{{value_json.KEY}}`.
std::string key_of(const Value& value_template) {
    const std::string& text = value_template.text();
    const std::string beginning = "{{value_json.";
    REQUIRE(text.starts_with(beginning));
    REQUIRE(text.ends_with("}}"));
    return text.substr(beginning.size(), text.size() - beginning.size() - 2);
}

/// Every value template below, except the one for the availability.
void collect_keys(const Value& message, std::set<std::string>& state_keys) {
    for (const auto& [name, value] : message.members()) {
        if (name != "availability_template" && (name.ends_with("tpl") || name == "value_template")) {
            state_keys.insert(key_of(value));
        }
    }
}

TEST_CASE("every message fits in the buffer, and topics and unique IDs are all different") {
    Bench bench;
    std::set<std::string> topics;
    std::set<std::string> ids;
    for (std::size_t i = 0; i < kAnnouncements; ++i) {
        topics.insert(std::string(bench.announcer().topic(i).view()));
        ids.insert(bench.message(i)["unique_id"].text());
    }
    CHECK(topics.size() == kAnnouncements);
    CHECK(ids.size() == kAnnouncements);
}

TEST_CASE("every key that an entity reads is in the state message or in the availability") {
    Bench bench;
    bench.live.wired_c = 20.0F;
    bench.live.builtin_c = 20.0F;
    bench.live.wifi_rssi_dbm = -60;
    std::array<char, 4096> state_buffer{};
    const Value state = ot3::json::parse(
        std::string(*write_state(bench.id, bench.settings, bench.live, true, bench.fixes, state_buffer)));
    const Value online = ot3::json::parse(std::string(
        *write_availability(availability_of(bench.settings, bench.live, bench.fixes), bench.fixes, state_buffer)));
    std::set<std::string> keys;
    for (std::size_t i = 0; i < kAnnouncements; ++i) {
        const Value message = bench.message(i);
        collect_keys(message, keys);
        const Value& availability =
            message.has("availability") ? message["availability"]["value_template"] : message["availability_template"];
        INFO(availability.text());
        CHECK(online.has(key_of(availability)));
    }
    CHECK(keys.size() > 60);
    for (const std::string& key : keys) {
        INFO(key);
        CHECK(state.has(key));
    }
}

TEST_CASE("the device keeps its name whoever is the origin") {
    Bench bench;
    for (const std::size_t index : {kRoom, kSwitch, kFirstSensor, kFirstButton}) {
        const Value message = bench.message(index);
        CHECK(message["dev"]["name"].text() == "DIYLESS Thermostat 3");
        CHECK(message["dev"]["ids"][0].text() == "diyless_010203040506");
        CHECK(message["dev"]["sw"].text() == "9.8.7");
        CHECK(message["o"]["name"].text() == "Somebody");
        CHECK(message["o"]["url"].text() == "https://example.org/x");
    }
}

TEST_CASE("an origin without an address has none in the message, as Home Assistant refuses an empty one") {
    Bench bench;
    bench.origin.url = {};
    const Value message = bench.message(kFirstSensor);
    CHECK(message["o"]["name"].text() == "Somebody");
    CHECK_FALSE(message["o"].has("url"));
}

TEST_CASE("the room setpoint has the range and the step of the settings") {
    Bench bench;
    bench.settings.set<Id::RoomSpMin>(10);
    bench.settings.set<Id::RoomSpMax>(25);
    bench.settings.set<Id::RoomSpStep>(0.1F);
    const Value room = bench.message(kRoom);
    CHECK(room["min_temp"].number() == 10);
    CHECK(room["max_temp"].number() == 25);
    CHECK(room["temp_step"].number() == 0.1);
    CHECK(bench.message(kHotWater)["max_temp"].number() == 80);
    CHECK(bench.message(kHotWater)["temp_step"].number() == 1);
    CHECK(bench.message(kManual)["temp_step"].number() == 1);
}

TEST_CASE("B60: room limits that are the wrong way round are announced in their right order") {
    for (const bool is_fixed : {false, true}) {
        Bench bench;
        bench.fixes = is_fixed ? only(&MqttDeviations::setpoints_limited) : kMqttOriginal;
        bench.settings.set<Id::RoomSpMin>(25);
        bench.settings.set<Id::RoomSpMax>(18);
        const Value room = bench.message(kRoom);
        CHECK(room["min_temp"].number() == (is_fixed ? 18 : 25));
        CHECK(room["max_temp"].number() == (is_fixed ? 25 : 18));
    }
}

TEST_CASE("only the room can be cooled, and only with a boiler that supports it") {
    Bench bench;
    CHECK(bench.message(kRoom)["modes"].size() == 2);
    bench.live.boiler.cooling_supported = true;
    REQUIRE(bench.message(kRoom)["modes"].size() == 3);
    CHECK(bench.message(kRoom)["modes"][1].text() == "cool");
    CHECK(bench.message(kHotWater)["modes"].size() == 2);
    CHECK(bench.message(kManual)["modes"].size() == 2);
}

TEST_CASE("a sensor becomes unknown after two periods without a message, but not before a minute") {
    Bench bench;
    bench.settings.set<Id::HaStatePeriod>(30);
    CHECK(bench.message(kFirstSensor)["expire_after"].number() == 60);
    bench.settings.set<Id::HaStatePeriod>(255);
    CHECK(bench.message(kFirstSensor)["expire_after"].number() == 510);
}

TEST_CASE("the buttons are announced below their own topics") {
    Bench bench;
    CHECK(bench.announcer().topic(kFirstButton).view() ==
          "homeassistant/button/diyless_010203040506_btnDisplayOn/config");
    CHECK(bench.message(kFirstButton)["command_topic"].text() ==
          "diyless_thermostat_010203040506/cmnd/things/thermostat/properties/btnDisplayOn");
    CHECK(withdrawal_topic(0).view() == "homeassistant/climate/diyless_thermostat_dhw/config");
    CHECK(withdrawal_topic(2).view() == "homeassistant/climate/diyless_thermostat_climate/config");
}

TEST_CASE("an announcement that does not fit is nothing") {
    Bench bench;
    for (const std::size_t index : {kRoom, kSwitch, kFirstSensor, kFirstButton}) {
        const std::size_t needed = bench.announcer().message(index, bench.buffer)->size();
        const std::span<char> exact = std::span(bench.buffer).first(needed);
        CHECK(bench.announcer().message(index, exact).has_value());
        CHECK_FALSE(bench.announcer().message(index, exact.first(needed - 1)).has_value());
    }
}

TEST_CASE("B51: only the entities of the pushed outside temperature change their availability") {
    Bench bench;
    std::array<std::string, kAnnouncements> before;
    for (std::size_t i = 0; i < kAnnouncements; ++i) {
        before.at(i) = bench.announcer().message(i, bench.buffer).value();
    }
    bench.fixes = only(&MqttDeviations::outside_has_own_group);
    std::size_t changed = 0;
    for (std::size_t i = 0; i < kAnnouncements; ++i) {
        const std::string after(bench.announcer().message(i, bench.buffer).value());
        const bool is_outside = std::string(bench.announcer().topic(i).view()).find("mqttOutSen") != std::string::npos;
        CHECK((after != before.at(i)) == is_outside);
        if (is_outside) {
            ++changed;
            CHECK(ot3::json::parse(after)["availability"]["value_template"].text() == "{{value_json.mqttOutSensor}}");
        }
    }
    CHECK(changed == 4);
}

TEST_CASE("B172: the fault flags are announced as a text, and no other entity changes") {
    Bench original;
    Bench fixed;
    fixed.fixes = only(&MqttDeviations::fault_flags_are_text);
    std::size_t changed = 0;
    for (std::size_t i = 0; i < kAnnouncements; ++i) {
        const std::string before(original.announcer().message(i, original.buffer).value());
        const std::string after(fixed.announcer().message(i, fixed.buffer).value());
        if (before == after) {
            continue;
        }
        ++changed;
        CHECK(fixed.announcer().topic(i).view() == original.announcer().topic(i).view());
        CHECK(fixed.announcer().topic(i).view() == "homeassistant/sensor/diyless_010203040506/otFaultFlags/config");
        const Value number = ot3::json::parse(before);
        const Value text = ot3::json::parse(after);
        CHECK(number["state_class"].text() == "measurement");
        CHECK(number["suggested_display_precision"].number() == 0);
        CHECK_FALSE(text.has("state_class"));
        CHECK_FALSE(text.has("suggested_display_precision"));
        CHECK_FALSE(text.has("unit_of_measurement"));
        CHECK_FALSE(text.has("device_class"));
        CHECK(text.members().size() + 2 == number.members().size());
        CHECK(text["unique_id"].text() == "diyless_010203040506_otFaultFlags");
        CHECK(text["name"].text() == number["name"].text());
        CHECK(text["state_topic"].text() == number["state_topic"].text());
        // Tried with Home Assistant 2026.12.4: an empty text would break the entity on the way back to the original.
        CHECK(number["value_template"].text() == "{{value_json.FaultFlags}}");
        CHECK(text["value_template"].text() == "{{value_json.FaultFlags or None}}");
    }
    CHECK(changed == 1);
}

TEST_CASE("B61: cool is announced while it is the mode, also without support") {
    Bench bench;
    REQUIRE(bench.settings.set(Id::ChMode, std::string_view("cool")));
    CHECK(bench.message(kRoom)["modes"].size() == 2);
    bench.fixes = only(&MqttDeviations::current_mode_announced);
    REQUIRE(bench.message(kRoom)["modes"].size() == 3);
    CHECK(bench.message(kRoom)["modes"][1].text() == "cool");
    CHECK(bench.message(kManual)["modes"].size() == 2);
    REQUIRE(bench.settings.set(Id::ChMode, std::string_view("heat")));
    CHECK(bench.message(kRoom)["modes"].size() == 2);
}

}  // namespace
