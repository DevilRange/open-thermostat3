#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "live_message.h"
#include "ot3/settings_requests.h"
#include "settings_bench.h"
#include "web_bench.h"

namespace {

using ot3::schedule::HoldMode;
using ot3::settings::Id;

std::string live(const ot3::settings::Settings& settings, const ot3::network::Readings& readings) {
    std::array<char, 1024> buffer{};
    ot3::network::JsonPrinter json(buffer);
    json.open_object();
    ot3::network::write_live_state(json, settings, readings);
    json.close_object();
    REQUIRE(json.result().has_value());
    return std::string(*json.result());
}

TEST_CASE("live state: the action while the boiler does not answer, and while it works") {
    ot3::settings::Settings settings;
    ot3::network::Readings readings;
    REQUIRE((settings.get<Id::ChMode>() == "heat" || ot3::settings::set_heating_mode(settings, "heat")));
    REQUIRE((settings.get<Id::DhwMode>() == "water" || ot3::settings::set_hot_water_mode(settings, "water")));
    const auto action = [&](const char* name) { return ot3::json::parse(live(settings, readings))[name].text(); };
    CHECK(action("c_action") == "idle");  // the first minute after a start
    CHECK(action("w_action") == "idle");
    readings.boiler.is_lost = true;
    CHECK(action("c_action").empty());
    CHECK(action("w_action").empty());
    CHECK(action("c_current") == "nan");
    readings.boiler.is_lost = false;
    readings.boiler.model.ch_active = true;
    readings.boiler.model.dhw_active = true;
    CHECK(action("c_action") == "idle");  // no flame: the pump runs on (spec 03d, 4.3 "Action")
    CHECK(action("w_action") == "heating");
    readings.boiler.model.flame = true;
    CHECK(action("c_action") == "heating");
    readings.boiler.model.cooling_active = true;
    CHECK(action("c_action") == "heating");  // it counts only in the mode cool
    REQUIRE(ot3::settings::set_heating_mode(settings, "cool"));
    CHECK(action("c_action") == "cooling");
    readings.boiler.model.cooling_active = false;
    CHECK(action("c_action") == "idle");
    readings.boiler.cooling_requested = true;
    CHECK(action("c_action") == "cooling");
}

TEST_CASE("B80: the live state tells no water temperature after DATA-INVALID, and 0.0 before the first answer") {
    using ot3::link::ValueState;
    ot3::settings::Settings settings;
    REQUIRE(ot3::settings::set_heating_mode(settings, "manual"));
    ot3::network::Readings readings;
    const auto value = [&](const char* name) { return ot3::json::parse(live(settings, readings))[name].text(); };
    CHECK(value("c_current") == "0.0");
    CHECK(value("w_current") == "0.0");
    readings.boiler.model.flow_c = {.value = 0.0F, .state = ValueState::NoValue};
    readings.boiler.model.dhw_c = {.value = 0.0F, .state = ValueState::NoValue};
    CHECK(value("c_current") == "nan");
    CHECK(value("w_current") == "nan");
    readings.boiler.model.flow_c = {.value = 45.0F, .state = ValueState::Valid};
    readings.boiler.model.dhw_c = {.value = 52.5F, .state = ValueState::Valid};
    CHECK(value("c_current") == "45.0");
    CHECK(value("w_current") == "52.5");
}

TEST_CASE("live state: a manual target above CH max is told as it is stored (spec 03c, 4.7)") {
    ot3::settings::Settings settings;
    ot3::settings::set_heating_mode(settings, "manual");
    REQUIRE(settings.set(Id::ManualSetpoint, 65.0F));
    REQUIRE(settings.set(Id::ChLimit, 45.0F));
    const ot3::json::Value state = ot3::json::parse(live(settings, {}));
    CHECK(state["c_target"].text() == "65.0");
    CHECK(state["c_max"].number() == 45);
}

TEST_CASE("B60: room limits the wrong way round count as if they were swapped, for dial and target") {
    ot3::settings::Settings settings;
    REQUIRE((settings.get<Id::ChMode>() == "heat" || ot3::settings::set_heating_mode(settings, "heat")));
    settings.set<Id::RoomSpMin>(std::uint8_t{25});
    settings.set<Id::RoomSpMax>(std::uint8_t{18});
    const ot3::json::Value state = ot3::json::parse(live(settings, {}));
    CHECK(state["c_min"].number() == 18);
    CHECK(state["c_max"].number() == 25);
    const auto sent = [&settings](std::string_view target) {
        return ot3::network::take_live_message(settings, {}, {}, target);
    };
    CHECK(sent("c_target=21.5") == 21.5F);
    CHECK(sent("c_target=30") == 25.0F);
    CHECK(sent("c_target=5") == 18.0F);
}

TEST_CASE("live state: with everything that can be in it, it fits in the memory of the web server") {
    ot3::settings::Settings settings;
    ot3::network::Readings readings;
    readings.room_sensor.fallback = {.active = true, .minutes = 4'000'000'000};
    readings.hold = {.mode = HoldMode::Vacation, .temperature_c = -39.96F, .until_s = 4'000'000'000};
    const std::string text = live(settings, readings);
    // The page keeps what it once got by the WebSocket, so a field that comes and goes is only in /system-status (F01).
    CHECK_FALSE(ot3::json::parse(text).has("roomFallbackMin"));
    CHECK(text.size() < 700);
}

TEST_CASE("holdLeft: only for a timed hold while the unit has no clock") {
    ot3::settings::Settings settings;
    ot3::network::Readings readings;
    const auto state = [&settings, &readings] { return ot3::json::parse(live(settings, readings)); };
    CHECK_FALSE(state().has("holdLeft"));
    readings.hold = {.mode = HoldMode::Boost, .temperature_c = 23.0F, .until_s = 0, .left_s = 3'600};
    CHECK(state()["holdLeft"].number() == 3'600);
    CHECK(state()["holdUntil"].number() == 0);
    readings.hold.left_s.reset();  // without an end
    CHECK_FALSE(state().has("holdLeft"));
    readings.hold = {.mode = HoldMode::Boost, .temperature_c = 23.0F, .until_s = 1'770'000'000, .left_s = 3'600};
    CHECK_FALSE(state().has("holdLeft"));
    readings.hold = {.mode = HoldMode::Off, .temperature_c = 0.0F, .until_s = 0, .left_s = 5};
    CHECK_FALSE(state().has("holdLeft"));
}

}  // namespace
