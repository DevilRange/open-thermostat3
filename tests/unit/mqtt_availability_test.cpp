#include "ot3/mqtt_availability.h"

#include <doctest/doctest.h>

#include <array>
#include <string>

#include "json.h"
#include "mqtt_fixes.h"
#include "ot3/mqtt_ranges.h"

namespace {

using namespace ot3::mqtt;
using ot3::settings::Id;
using ot3::test::kMqttOriginal;
using ot3::test::only;

struct Bench {
    ot3::settings::Settings settings;
    LiveValues live;
    MqttDeviations fixes = kMqttOriginal;
    std::array<char, 512> buffer{};
};

TEST_CASE("a source is online when it has a value, whether it is selected or not") {
    Bench bench;
    struct Row {
        SourceReport LiveValues::* source;
        Group group;
    };
    for (const Row& row : {Row{&LiveValues::pushed_room, Group::PushedRoom}, Row{&LiveValues::builtin, Group::Builtin},
                           Row{&LiveValues::wired, Group::Wired}, Row{&LiveValues::diyless, Group::Diyless},
                           Row{&LiveValues::weather_api, Group::WeatherApi},
                           Row{&LiveValues::open_weather_map, Group::OpenWeatherMap}}) {
        INFO(name_of(row.group));
        const auto bit = static_cast<std::size_t>(row.group);
        SourceReport& source = bench.live.*row.source;
        const Availability before = availability_of(bench.settings, bench.live, bench.fixes);
        CHECK_FALSE(before.test(bit));
        source.selected = true;
        CHECK_FALSE(availability_of(bench.settings, bench.live, bench.fixes).test(bit));
        source.selected = false;
        source.connected = true;
        CHECK((availability_of(bench.settings, bench.live, bench.fixes) ^ before) == Availability().set(bit));
        source = kNoSource;
    }
}

TEST_CASE("Bluetooth, boiler and display in the availability") {
    Bench bench;
    const auto is_online = [&bench](Group group) {
        return availability_of(bench.settings, bench.live, bench.fixes).test(static_cast<std::size_t>(group));
    };
    CHECK(is_online(Group::Climate));
    CHECK_FALSE(is_online(Group::Bluetooth));
    bench.live.bluetooth = kNoBluetooth;
    CHECK_FALSE(is_online(Group::Bluetooth));
    bench.live.bluetooth->connected = true;
    CHECK(is_online(Group::Bluetooth));
    CHECK(is_online(Group::OpenTherm));
    bench.live.boiler_lost = true;
    CHECK_FALSE(is_online(Group::OpenTherm));
    bench.settings.set<Id::DispDimTout>(0);
    bench.settings.set<Id::DispOffTout>(30);
    CHECK_FALSE(is_online(Group::ScreenDim));
    CHECK(is_online(Group::ScreenOff));
    bench.settings.set<Id::DispDimTout>(30);
    bench.settings.set<Id::DispOffTout>(0);
    CHECK(is_online(Group::ScreenDim));
    CHECK_FALSE(is_online(Group::ScreenOff));
}

TEST_CASE("B59: the button that turns the screen off is available with every off time") {
    Bench bench;
    const auto is_online = [&bench](Group group) {
        return availability_of(bench.settings, bench.live, bench.fixes).test(static_cast<std::size_t>(group));
    };
    bench.settings.set<Id::DispDimTout>(0);
    bench.settings.set<Id::DispOffTout>(0);
    CHECK_FALSE(is_online(Group::ScreenOff));
    bench.fixes = only(&MqttDeviations::screen_off_available);
    CHECK(is_online(Group::ScreenOff));
    CHECK_FALSE(is_online(Group::ScreenDim));
    bench.settings.set<Id::DispOffTout>(30);
    CHECK(is_online(Group::ScreenOff));
}

TEST_CASE("the range of the manual setpoint is the narrowest of all limits") {
    Bench bench;
    ot3::link::BoilerModel& boiler = bench.live.boiler;
    const auto range = [&] { return manual_range(bench.settings, boiler, false); };
    boiler.ch_upper_c = 75;
    boiler.max_ch_setpoint_c = 70;
    CHECK(range().lowest_c == 10.0F);
    CHECK(range().highest_c == 70.0F);
    boiler.ch_upper_c = 65;
    CHECK(range().highest_c == 65.0F);
    bench.settings.set<Id::ChMin>(37.0F);
    bench.settings.set<Id::ChLimit>(56.5F);
    CHECK(range().lowest_c == 37.0F);
    CHECK(range().highest_c == 56.5F);
    bench.settings.set<Id::ChLimit>(10.0F);  // means "none"
    CHECK(range().highest_c == 65.0F);
    boiler.ch_upper_c = 100;
    boiler.max_ch_setpoint_c = 90;
    CHECK(range().highest_c == 80.0F);
    boiler.max_ch_setpoint_c = 0;  // not told yet
    CHECK(range().highest_c == 10.0F);
}

TEST_CASE("B53: a limit that the boiler has not told does not narrow the manual setpoint") {
    Bench bench;
    ot3::link::BoilerModel& boiler = bench.live.boiler;
    const auto highest_c = [&] { return manual_range(bench.settings, boiler, true).highest_c; };
    boiler.ch_upper_c = 0;
    boiler.max_ch_setpoint_c = 0;
    CHECK(highest_c() == 80.0F);
    bench.settings.set<Id::ChLimit>(56.0F);
    CHECK(highest_c() == 56.0F);
    bench.settings.set<Id::ChLimit>(0.0F);
    boiler.max_ch_setpoint_c = 70;
    CHECK(highest_c() == 70.0F);
    boiler.max_ch_setpoint_c = 0;
    boiler.ch_upper_c = 65;
    CHECK(highest_c() == 65.0F);
}

TEST_CASE("B51: the pushed outside temperature has an availability of its own") {
    Bench bench;
    const auto message = [&bench] {
        const auto text =
            write_availability(availability_of(bench.settings, bench.live, bench.fixes), bench.fixes, bench.buffer);
        return ot3::json::parse(std::string(text.value()));
    };
    bench.live.pushed_outside = {.selected = true, .connected = true, .temperature_c = 3.0F, .last_seen_s = 0};
    CHECK_FALSE(message().has("mqttOutSensor"));
    bench.fixes = only(&MqttDeviations::outside_has_own_group);
    CHECK(message()["mqttOutSensor"].text() == "online");
    CHECK(message()["mqttSensor"].text() == "offline");
    bench.live.pushed_outside.connected = false;
    CHECK(message()["mqttOutSensor"].text() == "offline");
}

}  // namespace
