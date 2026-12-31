// What page, screen and MQTT share: ranges of the setpoints, numbers of the boiler, names of the room sensors.
#include <doctest/doctest.h>

#include <cmath>

#include "ot3/mqtt_ranges.h"
#include "ot3/room_limits.h"
#include "ot3/room_source_names.h"

namespace {

using ot3::link::BoilerModel;
using ot3::settings::Id;
using ot3::settings::Settings;

TEST_CASE("the limits of the room setpoint are a valid pair, also if they are stored the wrong way round (B60)") {
    Settings settings;
    settings.set<Id::RoomSpMin>(16);
    settings.set<Id::RoomSpMax>(24);
    const auto limits = ot3::settings::room_limits(settings);
    CHECK(limits.lowest_c == 16.0F);
    CHECK(limits.highest_c == 24.0F);
    settings.set<Id::RoomSpMin>(24);
    settings.set<Id::RoomSpMax>(16);
    const auto in_order = ot3::settings::room_limits(settings);
    CHECK(in_order.lowest_c == 16.0F);
    CHECK(in_order.highest_c == 24.0F);
}

TEST_CASE("hot water: 30 to 80 at the screen and in Home Assistant, at the page what the boiler takes of it (B146)") {
    CHECK(ot3::mqtt::hot_water_range() == ot3::mqtt::SetpointRange{.lowest_c = 30.0F, .highest_c = 80.0F});
    BoilerModel boiler;
    CHECK(dhw_setpoint_choice(boiler).lower_c == 30);
    CHECK(dhw_setpoint_choice(boiler).upper_c == 80);  // not the 70 that is assumed for the words to the boiler
    boiler.dhw_range_is_known = true;
    boiler.dhw_lower_c = 35;
    boiler.dhw_upper_c = 60;
    CHECK(dhw_setpoint_choice(boiler).lower_c == 35);
    CHECK(dhw_setpoint_choice(boiler).upper_c == 60);
    boiler.dhw_lower_c = 20;
    boiler.dhw_upper_c = 90;
    CHECK(dhw_setpoint_choice(boiler).lower_c == 30);
    CHECK(dhw_setpoint_choice(boiler).upper_c == 80);
}

TEST_CASE("a number of the boiler: none before the first answer and after DATA-INVALID (B80), and 0 if it sent 0") {
    using ot3::link::ValueState;
    CHECK(std::isnan(told_number(ot3::link::BoilerValue{})));
    CHECK(told_number(ot3::link::BoilerValue{.value = 0.0F, .state = ValueState::Valid}) == 0.0F);
    CHECK(told_number(ot3::link::BoilerValue{.value = 41.5F, .state = ValueState::Valid}) == 41.5F);
    CHECK(std::isnan(told_number(ot3::link::BoilerValue{.value = 41.5F, .state = ValueState::NoValue})));
}

TEST_CASE("the names of the room sensors belong to the numbers of the setting (spec 03a)") {
    Settings settings;
    CHECK(room_source_name(settings) == "BuiltIn");
    settings.set<Id::TempSource>(1);
    CHECK(room_source_name(settings) == "MQTT");
    settings.set<Id::TempSource>(2);
    CHECK(room_source_name(settings) == "Bluetooth");
    settings.set<Id::TempSource>(3);
    CHECK(room_source_name(settings) == "External");
    settings.set<Id::TempSource>(4);
    CHECK(room_source_name(settings) == "BuiltIn");
}

}  // namespace
