#include "ot3/heating_action.h"

#include <doctest/doctest.h>

#include <string_view>

namespace {

using ot3::heating_action;
using ot3::link::BoilerModel;

ot3::LinkNow answering(bool cooling_requested = false) {
    return {.boiler_lost = false, .cooling_requested = cooling_requested};
}

TEST_CASE("heating needs the flame, whatever the bits for cooling say") {
    for (const std::string_view mode : {"heat", "manual"}) {
        INFO(mode);
        for (const bool cooling : {false, true}) {
            BoilerModel boiler;
            boiler.cooling_active = cooling;
            CHECK(heating_action(mode, boiler, answering(cooling)) == "idle");
            boiler.ch_active = true;
            CHECK(heating_action(mode, boiler, answering(cooling)) == "idle");
            boiler.flame = true;
            CHECK(heating_action(mode, boiler, answering(cooling)) == "heating");
            boiler.ch_active = false;  // the flame is for the hot water
            CHECK(heating_action(mode, boiler, answering(cooling)) == "idle");
        }
    }
}

TEST_CASE("cooling is told when the boiler does it or when we ask for it, only in the mode cool") {
    BoilerModel boiler;
    boiler.ch_active = true;
    boiler.flame = true;
    CHECK(heating_action("cool", boiler, answering(false)) == "idle");
    CHECK(heating_action("cool", boiler, answering(true)) == "cooling");
    boiler.cooling_active = true;
    CHECK(heating_action("cool", boiler, answering(false)) == "cooling");
    CHECK(heating_action("off", boiler, answering(true)) == "off");
}

TEST_CASE("the hot water is heated or idle while its mode is on") {
    BoilerModel boiler;
    boiler.flame = true;
    CHECK(ot3::hot_water_action("water", boiler, answering()) == "idle");
    CHECK(ot3::hot_water_action("off", boiler, answering()) == "off");
    boiler.dhw_active = true;
    CHECK(ot3::hot_water_action("water", boiler, answering()) == "heating");
    CHECK(ot3::hot_water_action("off", boiler, answering()) == "off");
    CHECK(ot3::hot_water_action("", boiler, answering()) == "off");  // a word that nobody knows
}

TEST_CASE("while the boiler is lost nothing is told but off (spec 03d, 4.3)") {
    BoilerModel boiler;  // what it said last
    boiler.ch_active = true;
    boiler.flame = true;
    boiler.dhw_active = true;
    constexpr ot3::LinkNow kLost{.boiler_lost = true, .cooling_requested = true};
    for (const std::string_view mode : {"heat", "manual", "cool"}) {
        INFO(mode);
        CHECK(heating_action(mode, boiler, kLost).empty());
    }
    CHECK(heating_action("off", boiler, kLost) == "off");
    CHECK(ot3::hot_water_action("water", boiler, kLost).empty());
    CHECK(ot3::hot_water_action("off", boiler, kLost) == "off");
}

}  // namespace
