// The age of the last value, which the web page and MQTT show as "last seen".
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <random>

#include "control_rig.h"
#include "ot3/builtin_sensor.h"
#include "ot3/external_sensor.h"
#include "ot3/outside_temperature.h"
#include "ot3/pushed_temperature.h"
#include "ot3/sensor_rules.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;

constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kHourMs = 3'600'000;
constexpr std::uint32_t kLimitMs = 120'000;

TEST_CASE("nothing before the first value, also after the time for it") {
    Freshness freshness(kLimitMs);
    CHECK_FALSE(freshness.age_ms(0).has_value());
    freshness.update(0);
    freshness.update(kLimitMs);
    CHECK(freshness.expired());
    CHECK_FALSE(freshness.age_ms(kLimitMs).has_value());
    freshness.value_arrived(kLimitMs);
    CHECK(freshness.age_ms(kLimitMs) == 0U);
}

TEST_CASE("the age goes on when the value has expired and when the source is chosen, until the next value") {
    for (const std::uint32_t start_ms : {0U, 5000U, 0xFFFFF000U}) {  // the last one crosses the wrap
        CAPTURE(start_ms);
        Freshness freshness(kLimitMs);
        freshness.value_arrived(start_ms);
        freshness.update(start_ms + kLimitMs + kSecondMs);
        CHECK(freshness.expired());
        CHECK(freshness.age_ms(start_ms + kLimitMs + kSecondMs) == kLimitMs + kSecondMs);
        freshness.source_chosen();
        freshness.update(start_ms + kHourMs);  // the wait for a new value begins
        CHECK(freshness.age_ms(start_ms + kHourMs) == kHourMs);
        freshness.value_arrived(start_ms + kHourMs);
        CHECK(freshness.age_ms(start_ms + kHourMs + 1) == 1U);
    }
}

TEST_CASE("a value that came after the time of this pass is new, not 49.7 days old") {
    Freshness freshness(kLimitMs);
    freshness.value_arrived(1010);
    CHECK(freshness.age_ms(1000) == 0U);
    freshness.value_arrived(5);
    CHECK(freshness.age_ms(0xFFFFFFF0U) == 0U);
}

TEST_CASE("for a year without a value: right for 24 days, then it stays there, also at each wrap") {
    constexpr std::uint64_t kYearMs = 365ULL * 24 * kHourMs;
    Freshness freshness(kLimitMs);
    std::uint64_t now_ms = 123'456;
    freshness.value_arrived(static_cast<std::uint32_t>(now_ms));
    std::mt19937 random(1);
    std::uniform_int_distribution<std::uint32_t> step_ms(1, kHourMs);
    std::uint64_t age_ms = 0;
    while (age_ms < kYearMs) {
        const std::uint32_t step = step_ms(random);
        age_ms += step;
        now_ms += step;
        const auto counter_ms = static_cast<std::uint32_t>(now_ms);
        freshness.update(counter_ms);
        REQUIRE(freshness.age_ms(counter_ms) == std::min<std::uint64_t>(age_ms, Freshness::kOldestMs));
    }
    const auto counter_ms = static_cast<std::uint32_t>(now_ms);
    freshness.value_arrived(counter_ms);
    freshness.update(counter_ms + kSecondMs);
    CHECK(freshness.age_ms(counter_ms + kSecondMs) == kSecondMs);
}

TEST_CASE("the wired sensor: since the last plausible report") {
    ExternalSensor sensor(Deviations{});
    CHECK_FALSE(sensor.age_ms(1000).has_value());
    sensor.report(1000, 85.0F);  // its value after power-on
    CHECK_FALSE(sensor.age_ms(1000).has_value());
    sensor.report(2000, 20.0F);
    sensor.report(4000, -300.0F);
    sensor.chosen();
    CHECK(sensor.age_ms(5000) == 3000U);
}

TEST_CASE("a pushed value: since the last one that was taken, and how many were") {
    PushedTemperature pushed(Deviations{});
    CHECK(pushed.push(1000, 20.0F) == PushResult::OtherSource);
    CHECK_FALSE(pushed.age_ms(1000).has_value());
    CHECK(pushed.taken() == 0);
    pushed.enable(true);
    CHECK(pushed.push(1500, 20.0F) == PushResult::Taken);
    CHECK(pushed.push(2000, 20.0F) == PushResult::Taken);
    CHECK(pushed.push(3000, 500.0F) == PushResult::OutOfRange);
    CHECK(pushed.age_ms(4000) == 2000U);
    CHECK(pushed.taken() == 2);
    CHECK(pushed.push(4000, 35.0F) == PushResult::Jump);  // the value in use goes on, but none was taken
    CHECK(pushed.age_ms(4000) == 0U);
    CHECK(pushed.taken() == 2);
    pushed.enable(false);
    pushed.chosen();
    CHECK(pushed.age_ms(5000) == 1000U);
}

TEST_CASE("a weather service: since its last answer") {
    WeatherReport report(kLimitMs);
    CHECK_FALSE(report.age_ms(1000).has_value());
    report.take(1000, 5.0F, 3.0F);
    report.update(1000 + (2 * kLimitMs));
    CHECK_FALSE(report.value(false).valid);
    CHECK(report.age_ms(1000 + (2 * kLimitMs)) == 2 * kLimitMs);
}

TEST_CASE("the built-in sensor: since its last measurement") {
    ot3::test::FakeBuiltin port;
    BuiltinSensor sensor(Deviations{});
    CHECK_FALSE(sensor.age_ms(0).has_value());
    std::optional<std::uint32_t> largest_ms;
    for (std::uint32_t now_ms = kSecondMs; now_ms <= 60 * kSecondMs; now_ms += kSecondMs) {
        sensor.update(now_ms);
        sensor.poll(now_ms, port);
        largest_ms = std::max(largest_ms, sensor.age_ms(now_ms));
    }
    REQUIRE(largest_ms.has_value());
    CHECK(*largest_ms > 0);
    CHECK(*largest_ms <= 12 * kSecondMs);  // every 5 s a measurement is started or read
}

}  // namespace
