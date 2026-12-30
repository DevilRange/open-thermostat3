#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>

#include "control_rig.h"
#include "original_behaviour.h"
#include "ot3/outside_temperature.h"

/// Outside source 3, the weather service of the vendor (docs/design-decisions.md, 65): ours never asks it. The boiler's
/// value counts instead, and without one the heating curve goes on.
namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::ControlRig;
using Origin = CurveOutside::Origin;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr std::uint32_t kHoldMs = 14'400'000;
constexpr BoilerOutside kTenDegrees{.value_c = 10.0F, .valid = true, .usable = true, .has_sensor = true};
constexpr BoilerOutside kNoAnswer{.value_c = 0.0F, .valid = false, .usable = true, .has_sensor = true};
constexpr BoilerOutside kNoSensor{.value_c = 0.0F, .valid = true, .usable = true, .has_sensor = false};
// The curve of the default settings.
constexpr float kFlowAtTenC = 42.0F;
constexpr float kFlowAtZeroC = 54.0F;

/// The heating curve with source 3, directly after a start.
struct CurveRig : ControlRig {
    explicit CurveRig(const BoilerOutside& boiler, double room_c = 18.0) {
        settings.heating.mode = HeatingMode::Heat;
        settings.heating.algorithm = Algorithm::Curve;
        settings.sensors.outside_source = OutsideSource::Diyless;
        readings.boiler = boiler;
        builtin.temperature_c = room_c;
    }
    void choose(OutsideSource source) {
        settings.sensors.outside_source = source;
        change_settings();
        passes(5);
    }
    [[nodiscard]] const CurveOutside& curve() const { return sensors.orders().curve_outside; }
    [[nodiscard]] float outside_c() const { return sensors.orders().outside_c; }
    [[nodiscard]] float flow_c() const { return controller.flow_setpoint(); }
};

TEST_CASE("source 3: after a start the curve heats at once, with the boiler's value or as at 0 degrees") {
    CurveRig with_sensor(kTenDegrees);
    with_sensor.pass();
    CHECK(with_sensor.curve().origin == Origin::Live);
    with_sensor.passes(30);
    CHECK(with_sensor.outside_c() == 10.0F);
    CHECK(with_sensor.flow_c() == kFlowAtTenC);
    CHECK(with_sensor.requests().heating);

    CurveRig without(kNoSensor);
    without.pass();
    CHECK(without.curve().origin == Origin::Assumed);
    without.passes(30);
    CHECK(std::isnan(without.outside_c()));  // told as unknown, not as 0
    CHECK(without.flow_c() == kFlowAtZeroC);
    CHECK(without.requests().heating);
}

TEST_CASE("source 3: a warm room is not heated") {
    for (const BoilerOutside& boiler : {kTenDegrees, kNoSensor}) {
        CurveRig rig(boiler, 25.0);
        for (int i = 0; i < 100; ++i) {
            rig.pass();
            CHECK_FALSE(rig.requests().heating);
        }
    }
}

TEST_CASE("source 3: a missing answer of the boiler changes nothing, after 4 hours the curve goes on as at 0 degrees") {
    CurveRig rig(kTenDegrees);
    rig.passes(30);
    for (int i = 0; i < 10; ++i) {
        rig.readings.boiler = kNoAnswer;
        rig.passes(5);
        CHECK(rig.curve().origin == Origin::Last);
        CHECK(rig.flow_c() == kFlowAtTenC);
        rig.readings.boiler = kTenDegrees;
        rig.passes(5);
        CHECK(rig.curve().origin == Origin::Live);
        CHECK(rig.flow_c() == kFlowAtTenC);
    }
    rig.readings.boiler = kNoAnswer;
    rig.pass();
    rig.pass(kHoldMs - 1);
    CHECK(rig.curve().origin == Origin::Last);
    rig.pass(1);
    CHECK(rig.curve().origin == Origin::Assumed);
    CHECK(rig.curve().value_c == 0.0F);
    rig.readings.boiler = kTenDegrees;
    rig.pass();
    CHECK(rig.curve().origin == Origin::Live);
}

TEST_CASE("source 3: which answers of the boiler count is the same as with source 6, also with an offset") {
    constexpr BoilerOutside kAnswers[] = {kTenDegrees,
                                          kNoAnswer,
                                          kNoSensor,
                                          {.value_c = 0.0F, .valid = true, .usable = true, .has_sensor = true},
                                          {.value_c = 99.0F, .valid = true, .usable = true, .has_sensor = true},
                                          {.value_c = -40.0F, .valid = true, .usable = true, .has_sensor = true},
                                          {.value_c = 5.0F, .valid = true, .usable = false, .has_sensor = true}};
    for (const BoilerOutside& answer : kAnswers) {
        CAPTURE(answer.value_c);
        OutsideReadings readings;
        readings.boiler = answer;
        readings.diyless = {.value_c = 4.0F, .valid = true};
        for (const std::int8_t steps : {std::int8_t{0}, std::int8_t{20}}) {
            const SensorSettings of_boiler{.outside_source = OutsideSource::BoilerDefault,
                                           .outside_offset_steps = steps};
            const SensorSettings of_vendor{.outside_source = OutsideSource::Diyless, .outside_offset_steps = steps};
            const float expected_c = select_outside(of_boiler, readings, {});
            const float value_c = select_outside(of_vendor, readings, {});
            CHECK((value_c == expected_c || (std::isnan(value_c) && std::isnan(expected_c))));
            CHECK(select_outside(of_vendor, readings, as_the_original()) == 4.0F);
        }
    }
}

TEST_CASE("source 3: another source is chosen while the unit runs") {
    CurveRig without(kNoSensor);
    without.passes(30);
    without.choose(OutsideSource::WeatherApi);
    CHECK(without.curve().origin == Origin::None);  // it waits for the first answer, as after a start
    without.sensors.weather_api().take(without.now_ms, 5.0F, 5.0F);
    without.pass();
    CHECK(without.curve().origin == Origin::Live);
    without.choose(OutsideSource::Diyless);
    CHECK(without.curve().origin == Origin::Last);
    CHECK(without.curve().value_c == 5.0F);
    without.pass(kHoldMs);
    CHECK(without.curve().origin == Origin::Assumed);
    without.choose(OutsideSource::BoilerDefault);  // as in the original: off without the boiler's value
    CHECK(without.curve().origin == Origin::None);
    CHECK_FALSE(without.requests().heating);
    without.choose(OutsideSource::Diyless);
    CHECK(without.curve().origin == Origin::Assumed);

    CurveRig with_sensor(kTenDegrees);
    with_sensor.passes(30);
    with_sensor.choose(OutsideSource::Pushed);
    CHECK(with_sensor.curve().origin == Origin::Last);
    CHECK(with_sensor.curve().value_c == 10.0F);
    with_sensor.choose(OutsideSource::Diyless);
    CHECK(with_sensor.curve().origin == Origin::Live);
}

TEST_CASE("source 3: with a service that is asked the curve waits 20 minutes for it, as for any other") {
    constexpr std::uint32_t kLimitMs = 1'200'000;
    OutsideBridge bridge(as_the_original());
    bridge.update(1000, OutsideSource::Diyless, kNan);
    bridge.update(kLimitMs, OutsideSource::Diyless, kNan);
    CHECK(bridge.curve().origin == Origin::None);
    bridge.update(1000 + kLimitMs, OutsideSource::Diyless, kNan);
    CHECK(bridge.curve().origin == Origin::Assumed);
}

}  // namespace
