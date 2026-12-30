// Weather services from end to end: settings, request, answer, settings pass, heating curve. What happens when the
// service fails: decisions 1 and 2, B06, spec 01, 8.4.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "original_behaviour.h"
#include "weather_house.h"

namespace ot3::weather {
namespace {

using namespace test;
using ot3::test::as_the_original;

/// Every way in which a service can fail.
std::vector<Reply> failures(Service service) {
    const std::string body = good_body(service, "30.0", "30.0");
    return {
        {.status = std::nullopt, .body = ""},                       // not there
        {.status = std::nullopt, .body = body},                     // broken off
        {.status = 200, .body = body, .takes_ms = 25'000},          // too slow
        {.status = 200, .body = body + std::string(5000, ' ')},     // huge
        {.status = 302, .body = body},                              // sent elsewhere
        {.status = 401, .body = R"({"error":{"code":2006}})"},      // wrong key
        {.status = 403, .body = R"({"error":{"code":2007}})"},      // quota used up
        {.status = 429, .body = ""},                                // the same
        {.status = 500, .body = body},                              // out of order
        {.status = 200, .body = body.substr(0, body.size() - 1)},   // cut off
        {.status = 200, .body = "<html>"},                          // damaged
        {.status = 200, .body = good_body(service, "null", "30")},  // no value
        {.status = 200, .body = good_body(service, "\"30\"", "30")},
        {.status = 200, .body = good_body(service, "30", "185.0")},
    };
}

TEST_CASE("weather and curve: a service that works") {
    for (const Source& each : kBoth) {
        House house(each.source);
        house.reply = good(each.service, "7.0");
        house.steps_for(24 * kHourMs, 5000);
        CHECK(house.heats_for(7.0, Origin::Live));
        CHECK(house.outside_c() == 7.0F);
        CHECK(house.requests_sent == 143);
        house.stored.set<Id::UsePerceivTemp>(true);
        house.steps_for(10'000);
        CHECK(house.heats_for(-20.0, Origin::Live));
        CHECK(house.requests_sent == 143);  // both values are known
    }
}

TEST_CASE("weather and curve: a failure of any kind, the value gets old, and it works again") {
    for (const Source& each : kBoth) {
        for (const Reply& failure : failures(each.service)) {
            CAPTURE(failure.status.value_or(0));
            CAPTURE(failure.body);
            House house(each.source);
            house.reply = good(each.service, "7.0");
            house.steps_for(20'000);
            REQUIRE(house.heats_for(7.0, Origin::Live));
            const std::uint32_t answered_ms = house.asked_ms + 1000;
            house.reply = failure;
            while (house.now_ms - answered_ms < 15 * kMinuteMs) {
                house.step();
            }
            CHECK(house.outside_c() == 7.0F);
            CHECK(house.requests_sent >= 4);
            CHECK(house.requests_sent <= 7);
            house.step();
            CHECK(std::isnan(house.outside_c()));  // for Hybrid, screen, page and MQTT
            house.steps_for(4 * kHourMs - 10'000, 10'000);
            CHECK(house.heats_for(7.0, Origin::Last));
            house.steps_for(20'000);
            CHECK(house.heats_for(0.0, Origin::Assumed));
            house.steps_for(20 * kHourMs, 10'000);
            CHECK(house.heats_for(0.0, Origin::Assumed));

            house.reply = good(each.service, "3.0");
            house.steps_for(100'000);
            CHECK(house.heats_for(3.0, Origin::Live));
            CHECK(house.outside_c() == 3.0F);
        }
    }
}

TEST_CASE("weather and curve: as the original, the last value for ever and 0.0 before the first") {
    for (const Source& each : kBoth) {
        for (const Reply& failure : failures(each.service)) {
            House house(each.source, as_the_original());
            house.reply = failure;
            house.steps_for(kHourMs, 5000);
            CHECK(house.outside_c() == 0.0F);
            CHECK(house.heats_for(0.0, Origin::Live));
            house.reply = good(each.service, "7.0");
            house.steps_for(100'000);
            CHECK(house.heats_for(7.0, Origin::Live));
            house.reply = failure;
            house.steps_for(48 * kHourMs, 30'000);
            CHECK(house.heats_for(7.0, Origin::Live));
            CHECK(house.outside_c() == 7.0F);
        }
    }
}

TEST_CASE("weather and curve: after a restart it waits for the first answer, 15 minutes at most") {
    House dead(OutsideSource::WeatherApi);
    dead.reply = {.status = 401, .body = ""};
    dead.steps_for(15 * kMinuteMs);
    CHECK_FALSE(dead.requests().heating);
    CHECK(dead.sensors.orders().curve_outside.origin == Origin::None);
    dead.steps_for(20'000);
    CHECK(dead.heats_for(0.0, Origin::Assumed));

    House healthy(OutsideSource::WeatherApi);
    healthy.reply = good(Service::WeatherApi, "7.0");
    healthy.online = false;
    healthy.steps_for(60'000);  // until the Wi-Fi is there
    CHECK_FALSE(healthy.requests().heating);
    healthy.online = true;
    healthy.steps_for(15'000);
    CHECK(healthy.heats_for(7.0, Origin::Live));
    CHECK(healthy.requests_sent == 1);
}

TEST_CASE("weather and curve: source changed while a request runs, the late answer counts nowhere") {
    House house(OutsideSource::WeatherApi);
    house.reply = good(Service::WeatherApi, "7.0");
    house.steps_for(590'000);
    house.reply.takes_ms = 15'000;
    house.reply.body = good_body(Service::WeatherApi, "30.0", "30.0");
    while (!house.runs) {
        house.step();
    }
    choose(house.stored, OutsideSource::OpenWeatherMap);
    house.steps_for(14'000);
    CHECK(house.requests_sent == 2);
    CHECK(std::isnan(house.outside_c()));
    CHECK(house.heats_for(7.0, Origin::Last));  // the curve bridges the change
    house.step();
    CHECK(house.requests_sent == 3);  // the new one follows at once
    house.reply = good(Service::OpenWeatherMap, "3.0");
    CHECK(std::isnan(house.outside_c()));
    house.steps_for(10'000);
    CHECK(house.heats_for(3.0, Origin::Live));

    choose(house.stored, OutsideSource::WeatherApi);  // back within 15 minutes: its own last value, not the late one
    house.reply = {.status = 500, .body = ""};
    house.steps_for(10'000);
    CHECK(house.heats_for(7.0, Origin::Live));
}

TEST_CASE("weather and curve: from a weather service to the boiler's sensor while a request runs") {
    House house(OutsideSource::OpenWeatherMap);
    house.reply = good(Service::OpenWeatherMap, "7.0");
    house.reply.takes_ms = 5000;
    house.step();
    CHECK(house.runs);
    choose(house.stored, OutsideSource::Boiler);
    house.readings.boiler = {.value_c = 2.0F, .valid = true, .usable = true, .has_sensor = true};
    house.steps_for(30'000);
    CHECK(house.heats_for(2.0, Origin::Live));
    CHECK(house.requests_sent == 1);
}

TEST_CASE("weather and Hybrid: gets the value, and unknown as soon as it is too old") {
    House house(OutsideSource::WeatherApi);
    house.settings.heating.algorithm = control::Algorithm::Hybrid;
    house.reply = good(Service::WeatherApi, "7.0");
    house.steps_for(30'000);
    REQUIRE(house.hybrid.last_request.has_value());
    CHECK(house.hybrid.last_request->outside_c == 7.0F);
    house.reply = {};
    house.steps_for(20 * kMinuteMs);
    CHECK(std::isnan(house.hybrid.last_request->outside_c));
}

TEST_CASE("weather and curve: a service that is dead across the wrap of the counter") {
    House house(OutsideSource::WeatherApi, {}, std::uint32_t{0} - (6 * kHourMs));
    house.reply = good(Service::WeatherApi, "7.0");
    house.steps_for(20'000);
    house.reply = {.status = 429, .body = ""};
    house.steps_for(24 * kHourMs, 10'000);
    CHECK(house.heats_for(0.0, Origin::Assumed));
    CHECK(std::isnan(house.outside_c()));
    CHECK(house.requests_sent > 1200);
    house.reply = good(Service::WeatherApi, "3.0");
    house.steps_for(100'000);
    CHECK(house.heats_for(3.0, Origin::Live));
}

}  // namespace
}  // namespace ot3::weather
