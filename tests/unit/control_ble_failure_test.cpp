// A Bluetooth thermometer whose sensor chip has died, together with the control: what heats meanwhile, the built-in
// sensor that stands in (F01), and the way back (B161, B162).
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "control_ble_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::control::test;
using ot3::sensors::SensorDeviations;

constexpr int kMinuteS = 60;

/// Sends every 10 s; `counts` is false if its chip is dead.
void run(BleRig& rig, int seconds, std::int16_t hundredths_c, bool counts) {
    for (int second = 0; second < seconds; ++second) {
        if (second % 10 == 0) {
            rig.counter = static_cast<std::uint8_t>(rig.counter - (counts ? 0 : 1));
            rig.send(kAddress, hundredths_c);
        }
        rig.step();
    }
}

/// Heats with 20 degrees from a thermometer that works.
struct HeatingRig : BleRig {
    explicit HeatingRig(bool with_builtin) : BleRig(RoomSource::Ble, kConfigured) {
        settings.sensors.fallback_to_builtin = with_builtin;
        change_settings();
        run(*this, 5 * kMinuteS, 2000, true);
        REQUIRE(requests().heating);
    }
};

TEST_CASE("B161 and control: a dead thermometer below the target heats for 30 minutes, then the built-in one decides") {
    HeatingRig rig(true);
    run(rig, 30 * kMinuteS - 11, 2000, false);
    CHECK(rig.room().raw_c == 20.0F);
    CHECK(rig.requests().heating);
    CHECK_FALSE(rig.active());
    run(rig, 20, 2000, false);
    CHECK(rig.thermometer.repeats_itself());
    CHECK(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.room().raw_c == doctest::Approx(23.0).epsilon(0.0001));
    run(rig, 6 * 60 * kMinuteS, 2000, false);
    CHECK(rig.active());
    CHECK_FALSE(rig.requests().heating);  // it is 23, not 20

    run(rig, kMinuteS, 2100, true);  // a new battery
    CHECK_FALSE(rig.thermometer.repeats_itself());
    run(rig, 20 * kMinuteS, 2100, true);
    CHECK_FALSE(rig.active());
    CHECK(rig.room().raw_c == 21.0F);
}

TEST_CASE("B161 and control: without the built-in sensor it is a failed sensor, until the next new value") {
    HeatingRig rig(false);
    run(rig, 31 * kMinuteS, 2000, false);
    CHECK(rig.heats_without_sensor());
    run(rig, 20, 2400, true);
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.room().raw_c == 24.0F);
}

TEST_CASE("B161 and control: as the original, the dead thermometer heats for ever") {
    HeatingRig rig(true);
    rig.thermometer = BleThermometer(SensorDeviations{.repeating_thermometer_fails = false});
    run(rig, kMinuteS, 2000, true);
    run(rig, 24 * 60 * kMinuteS, 2000, false);
    CHECK(rig.requests().heating);
    CHECK_FALSE(rig.active());
    CHECK(rig.room().raw_c == 20.0F);
}

TEST_CASE("B162 and control: 0.00 degrees and 0 % is no room to heat for") {
    for (const bool is_fixed : {true, false}) {
        CAPTURE(is_fixed);
        BleRig rig(RoomSource::Ble, kConfigured);
        rig.thermometer = BleThermometer(SensorDeviations{.empty_value_is_none = is_fixed});
        rig.settings.sensors.fallback_to_builtin = true;
        rig.step();
        for (int second = 0; second < 5 * kMinuteS; ++second) {
            std::vector<std::uint8_t> data = ot3::sensors::test::custom_packet(1);
            std::fill(data.begin() + 10, data.begin() + 14, std::uint8_t{0});
            CHECK(rig.thermometer.receive(rig.now_ms, {.sender = kAddress, .data = data}) == !is_fixed);
            rig.step();
        }
        CHECK(rig.requests().heating == !is_fixed);
        CHECK(rig.active() == is_fixed);
    }
}

/// One impossible value in five minutes. Another rig hears nothing in its place.
void check_one(std::int16_t hundredths_c) {
    CAPTURE(hundredths_c);
    HeatingRig with(true);
    HeatingRig without(true);
    for (int second = 0; second < 5 * kMinuteS; ++second) {
        if (second == 100) {
            with.send(kAddress, hundredths_c);
            ++without.counter;
        } else if (second % 10 == 0) {
            with.send(kAddress, 2000);
            without.send(kAddress, 2000);
        }
        with.step();
        without.step();
        REQUIRE(with.requests().heating);
        REQUIRE(with.room().raw_c == 20.0F);
        REQUIRE(with.controller.flow_setpoint() == without.controller.flow_setpoint());
        REQUIRE_FALSE(with.active());
    }
}

TEST_CASE("a value outside the limits and control: one impossible value changes nothing in the heating") {
    check_one(-30000);
    check_one(32700);
}

TEST_CASE("a value outside the limits and control: with the check off it counts as any other") {
    HeatingRig rig(true);
    rig.thermometer = BleThermometer(SensorDeviations{.ble_range_checked = false});
    run(rig, kMinuteS, 2000, true);
    REQUIRE(rig.requests().heating);
    run(rig, 10, 32700, true);
    run(rig, kMinuteS, 2000, true);
    CHECK(rig.room().raw_c == 20.0F);
    CHECK_FALSE(rig.requests().heating);
}

TEST_CASE(
    "a value outside the limits and control: impossible values only, then the built-in sensor decides, until a good "
    "one") {
    HeatingRig rig(true);
    run(rig, 10 * kMinuteS, 32700, true);
    CHECK(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.room().raw_c == doctest::Approx(23.0).epsilon(0.0001));
    CHECK_FALSE(rig.requests().heating);
    run(rig, 20 * kMinuteS, 2100, true);
    CHECK_FALSE(rig.active());
    CHECK(rig.room().raw_c == 21.0F);

    HeatingRig alone(false);
    run(alone, 10 * kMinuteS, -30000, true);
    CHECK(alone.heats_without_sensor());
    run(alone, 20, 2400, true);
    CHECK_FALSE(alone.room().failed);
    CHECK(alone.room().raw_c == 24.0F);
}

}  // namespace
