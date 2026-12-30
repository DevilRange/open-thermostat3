// A weather service that cannot be asked, or that is asked for another place: what the heating curve does (B181,
// decision 71; spec 05b, section 8).
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "weather_house.h"

namespace ot3::weather {
namespace {

using namespace test;

void enter_key(House& house, std::string_view key) {
    CHECK(house.stored.set(Id::WeatherApi, key));
    CHECK(house.stored.set(Id::OpenWeatherApi, key));
}

void enter_position(House& house, float latitude, float longitude) {
    house.stored.set<Id::LocationLat>(latitude);
    house.stored.set<Id::LocationLng>(longitude);
}

TEST_CASE("weather and curve: without a key or a position it heats at once as at 0 degrees (B181)") {
    for (const Source& each : kBoth) {
        for (const bool has_key : {false, true}) {
            for (const bool has_position : {false, true}) {
                if (has_key && has_position) {
                    continue;
                }
                CAPTURE(has_key);
                CAPTURE(has_position);
                House house(each.source);
                house.reply = good(each.service, "27.0");
                enter_key(house, has_key ? kKeyA : "");
                enter_position(house, has_position ? 47.5F : 0.0F, 0.0F);
                house.step();
                CHECK(house.sensors.orders().curve_outside.origin == Origin::Assumed);
                house.steps_for(kHourMs, 5000);
                CHECK(house.requests_sent == 0);
                CHECK(house.heats_for(0.0, Origin::Assumed));
                CHECK(std::isnan(house.outside_c()));

                house.reply = good(each.service, "7.0");
                enter_key(house, kKeyA);
                enter_position(house, 0.0F, 6.5F);  // on the equator
                house.step();
                CHECK(house.requests_sent == 1);
                CHECK(house.heats_for(0.0, Origin::Assumed));
                house.steps_for(10'000);
                CHECK(house.heats_for(7.0, Origin::Live));
            }
        }
    }
}

TEST_CASE("weather and curve: with a key that does not fit or a position that is no number nobody waits (B181)") {
    for (const Source& each : kBoth) {
        for (const bool is_key : {false, true}) {
            CAPTURE(is_key);
            House house(each.source);
            house.reply = good(each.service, "7.0");
            if (is_key) {
                enter_key(house, std::string(300, 'k'));
            } else {
                enter_position(house, 47.5F, std::numeric_limits<float>::quiet_NaN());
            }
            house.step();
            CHECK(house.sensors.orders().curve_outside.origin == Origin::Assumed);
            house.steps_for(10 * kMinuteMs);
            CHECK(house.heats_for(0.0, Origin::Assumed));
            CHECK(house.requests_sent == 0);
            enter_key(house, kKeyA);
            enter_position(house, 47.5F, 6.5F);
            house.steps_for(10'000);
            CHECK(house.heats_for(7.0, Origin::Live));
        }
    }
}

TEST_CASE("weather and curve: moved to a place without an answer, the old value stays for 15 minutes and 4 hours") {
    for (const Source& each : kBoth) {
        House house(each.source);
        house.reply = good(each.service, "7.0");
        house.steps_for(20'000);
        const std::uint32_t answered_ms = house.asked_ms + 1000;
        house.reply = {.status = 500, .body = ""};
        enter_position(house, 60.0F, 25.0F);
        while (house.now_ms - answered_ms < 15 * kMinuteMs) {
            house.step();
        }
        CHECK(house.heats_for(7.0, Origin::Live));
        house.step();
        CHECK(house.heats_for(7.0, Origin::Last));
        house.steps_for(4 * kHourMs + 10'000, 10'000);
        CHECK(house.heats_for(0.0, Origin::Assumed));
    }
}

TEST_CASE("weather and curve: one coordinate of 0 is a place, and its answer is waited for (B181)") {
    for (const Source& each : kBoth) {
        for (const bool on_the_equator : {false, true}) {
            House house(each.source);
            house.reply = good(each.service, "7.0");
            enter_position(house, on_the_equator ? 0.0F : 51.5F, on_the_equator ? 6.5F : 0.0F);
            house.step();
            CHECK(house.requests_sent == 1);
            CHECK(house.sensors.orders().curve_outside.origin == Origin::None);
            house.steps_for(10'000);
            CHECK(house.heats_for(7.0, Origin::Live));
        }
    }
}

TEST_CASE("weather and curve: the key is deleted, the last value stays for 4 hours (B181)") {
    for (const Source& each : kBoth) {
        House house(each.source);
        house.reply = good(each.service, "7.0");
        house.steps_for(20'000);
        const std::uint32_t answered_ms = house.asked_ms + 1000;
        enter_key(house, "");
        while (house.now_ms - answered_ms < 15 * kMinuteMs) {
            house.step();
        }
        CHECK(house.heats_for(7.0, Origin::Live));
        house.step();
        CHECK(house.heats_for(7.0, Origin::Last));
        house.steps_for(4 * kHourMs - 10'000, 10'000);
        CHECK(house.heats_for(7.0, Origin::Last));
        house.steps_for(20'000);
        CHECK(house.heats_for(0.0, Origin::Assumed));
        CHECK(house.requests_sent == 1);
        enter_key(house, kKeyA);
        house.steps_for(10'000);
        CHECK(house.heats_for(7.0, Origin::Live));
    }
}

TEST_CASE("weather and curve: without the switch for it, 0/0 is asked for and the first answer waited for") {
    Deviations deviations;
    deviations.weather_needs_key_and_position = false;
    for (const Source& each : kBoth) {
        House house(each.source, deviations);
        house.reply = {.status = 401, .body = ""};
        enter_key(house, "");
        enter_position(house, 0.0F, 0.0F);
        house.steps_for(14 * kMinuteMs);
        CHECK(house.requests_sent > 40);
        CHECK(house.sensors.orders().curve_outside.origin == Origin::None);
        house.steps_for(2 * kMinuteMs);
        CHECK(house.heats_for(0.0, Origin::Assumed));
        house.reply = good(each.service, "27.0");
        house.steps_for(2 * kMinuteMs);
        CHECK(house.outside_c() == 27.0F);
    }
}

}  // namespace
}  // namespace ot3::weather
