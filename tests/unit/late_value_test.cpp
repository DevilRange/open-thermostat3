// A value that comes in the middle of a pass has a later time than the pass, which read the clock at its start. It is
// new then, not 49.7 days old. For every source of a room or outside temperature.
#include <doctest/doctest.h>

#include <cstdint>
#include <limits>

#include "control_rig.h"
#include "ot3/external_sensor.h"
#include "ot3/ot_presence.h"
#include "ot3/outside_temperature.h"
#include "ot3/pushed_temperature.h"
#include "ot3/sensor_rules.h"
#include "ot3/settings_pass.h"
#include "sensors_ble_bench.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;

constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint32_t kLimitMs = 120'000;
constexpr std::uint32_t kDayMs = 86'400'000;
constexpr std::uint32_t kLeadsMs[] = {0, 1, 50, 1'000, 2'000, 10'000, 60'000};
constexpr std::uint32_t kPassesMs[] = {500'000, kCounterMax - 30'000, kCounterMax - 5, kCounterMax, 0};

/// For each time of a pass and each time by which the value is later.
void for_all(const auto& body) {
    for (const std::uint32_t pass_ms : kPassesMs) {
        for (const std::uint32_t lead_ms : kLeadsMs) {
            CAPTURE(pass_ms);
            CAPTURE(lead_ms);
            body(pass_ms, pass_ms + lead_ms);
        }
    }
}

TEST_CASE("late value: fresh in its pass, whatever the state before, and good up to its limit") {
    enum class Before : std::uint8_t { Nothing, Waiting, Fresh, Expired };
    for (const Before before : {Before::Nothing, Before::Waiting, Before::Fresh, Before::Expired}) {
        for_all([before](std::uint32_t pass_ms, std::uint32_t value_ms) {
            Freshness freshness(kLimitMs);
            if (before == Before::Fresh) {
                freshness.value_arrived(pass_ms - 1'000);
            }
            if (before != Before::Nothing) {
                freshness.update(pass_ms - (before == Before::Expired ? 2 * kLimitMs : 500));
            }
            if (before == Before::Expired) {
                freshness.update(pass_ms - 1);
                REQUIRE(freshness.expired());
            }
            freshness.value_arrived(value_ms);
            freshness.update(pass_ms);
            CHECK(freshness.fresh());
            CHECK(freshness.age_ms(pass_ms) == 0U);
            freshness.update(value_ms + kLimitMs);
            CHECK(freshness.fresh());
            CHECK(freshness.age_ms(value_ms + kLimitMs) == kLimitMs);
            freshness.update(value_ms + kLimitMs + 1);
            CHECK(freshness.expired());
        });
    }
}

TEST_CASE("late value: more than 60 s ahead is old, and so is what is really 25, 40 or 49 days old") {
    Freshness ahead(kLimitMs);
    ahead.value_arrived(1'000'000 + 60'001);
    CHECK(ahead.age_ms(1'000'000) == Freshness::kOldestMs);
    ahead.update(1'000'000);
    CHECK(ahead.expired());
    for (const std::uint32_t days : {25U, 40U, 49U}) {
        CAPTURE(days);
        Freshness forgotten(kLimitMs);  // nobody has asked for it in all this time
        forgotten.value_arrived(5'000);
        CHECK(forgotten.age_ms(5'000 + (days * kDayMs)) == Freshness::kOldestMs);
        forgotten.update(5'000 + (days * kDayMs));
        CHECK(forgotten.expired());
    }
}

TEST_CASE("late value: an old one stays old in the last minute before the counter comes round, and after it") {
    Freshness freshness(kLimitMs);
    freshness.value_arrived(5'000);
    freshness.update(5'000 + kLimitMs + 1);
    freshness.update(5'000 + (24 * kDayMs));
    for (const std::uint32_t before_ms : {60'001U, 60'000U, 30'000U, 1U, 0U}) {  // 30'000: 49.7 days less 30 s
        CAPTURE(before_ms);
        freshness.update(5'000 - before_ms);
        CHECK(freshness.expired());
        CHECK(freshness.age_ms(5'000 - before_ms) == Freshness::kOldestMs);
    }
    freshness.update(6'000);
    CHECK(freshness.expired());
    freshness.value_arrived(7'000);
    freshness.update(6'990);
    CHECK(freshness.fresh());
}

TEST_CASE("late value: sent room and outside temperatures, chosen before or long ago, also without the switches") {
    Deviations original;
    original.pushed_failure_latched = false;
    original.silent_sensor_fails = false;
    for (const Deviations& deviations : {Deviations{}, original}) {
        for_all([&deviations](std::uint32_t pass_ms, std::uint32_t value_ms) {
            if (value_ms == 0) {
                return;  // the original takes the time 0 for no value (H23)
            }
            PushedTemperature pushed(deviations);
            pushed.enable(true);
            pushed.chosen();
            pushed.update(pass_ms - 1'000);
            REQUIRE(pushed.push(value_ms, 19.0F) == PushResult::Taken);
            pushed.update(pass_ms);
            CHECK(pushed.reading(pass_ms).ready);
            CHECK(pushed.reading(pass_ms).good);
            CHECK(pushed.push(value_ms, 35.0F) == PushResult::Jump);
            pushed.update(pass_ms);
            CHECK(pushed.reading(pass_ms).good);
        });
    }
}

TEST_CASE("late value: a sent one is good again after 49.7 days as in the original without the switch, not before") {
    Deviations original;
    original.pushed_failure_latched = false;
    original.silent_sensor_fails = false;
    PushedTemperature pushed(original);
    pushed.enable(true);
    pushed.chosen();
    REQUIRE(pushed.push(5'050, 19.0F) == PushResult::Taken);
    pushed.update(5'000);
    CHECK(pushed.reading(5'000).good);
    pushed.update(5'100);
    for (const std::uint32_t before_ms : {60'001U, 60'000U, 1'000U, 1U}) {
        CAPTURE(before_ms);
        pushed.update(5'050 - before_ms);
        CHECK_FALSE(pushed.reading(5'050 - before_ms).good);
    }
    pushed.update(5'050);
    CHECK(pushed.reading(5'050).good);
}

TEST_CASE("late value: the wired sensor, a weather service, Bluetooth and the boiler") {
    using ot3::sensors::BleThermometer;
    for_all([](std::uint32_t pass_ms, std::uint32_t value_ms) {
        ExternalSensor wired(Deviations{});
        wired.chosen();
        wired.update(pass_ms - 1'000);
        wired.report(value_ms, 19.0F);
        wired.update(pass_ms);
        CHECK(wired.reading().good);

        WeatherReport weather(kLimitMs);
        weather.take(value_ms, -5.0F, -8.0F);
        weather.update(pass_ms);
        CHECK(weather.value(false).valid);

        BleThermometer thermometer = ot3::sensors::test::chosen(pass_ms - 1'000);
        REQUIRE(ot3::sensors::test::send(thermometer, value_ms, ot3::sensors::test::custom_packet(1)));
        thermometer.update(pass_ms);
        CHECK(thermometer.is_good(pass_ms));
        thermometer.update(value_ms + 1'000);
        CHECK(thermometer.is_good(value_ms + 1'000));

        ot3::link::BoilerPresence boiler(pass_ms - 1'000, true);
        boiler.on_answer(value_ms);
        boiler.update(pass_ms);
        CHECK_FALSE(boiler.is_lost(pass_ms));
    });
}

TEST_CASE("late value: room and curve get it in the same settings pass, every minute for a day") {
    ot3::test::FakeBuiltin builtin;
    SettingsPass sensors(Deviations{});
    ControlSettings settings;
    settings.sensors.room_source = RoomSource::Pushed;
    settings.sensors.outside_source = OutsideSource::Pushed;
    std::uint32_t pass_ms = kCounterMax - (kDayMs / 2);
    static_cast<void>(sensors.run(pass_ms, settings, true, {}, builtin));
    for (int second = 1; second <= 86'400; ++second) {
        pass_ms += 1'000;
        if (second % 60 == 0) {
            const std::uint32_t lead_ms = kLeadsMs[static_cast<std::size_t>(second / 60) % 6];
            REQUIRE(sensors.pushed_room().push(pass_ms + lead_ms, 19.0F) == PushResult::Taken);
            REQUIRE(sensors.pushed_outside().push(pass_ms + lead_ms, -3.0F) == PushResult::Taken);
        }
        static_cast<void>(sensors.run(pass_ms, settings, false, {}, builtin));
        if (second >= 60) {
            REQUIRE(sensors.orders().room.valid);
            REQUIRE(sensors.orders().outside_c == -3.0F);
        }
    }
}

}  // namespace
