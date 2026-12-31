// Design decision 1: the outside sensor of the boiler fails, and the heating curve goes on. First the bridge alone,
// then with settings pass and control pass.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>

#include "control_rig.h"
#include "original_behaviour.h"
#include "ot3/outside_temperature.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::ControlRig;
using Origin = CurveOutside::Origin;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr std::uint32_t kHoldMs = 14'400'000;
constexpr OutsideSource kOfBoiler[] = {OutsideSource::Boiler, OutsideSource::BoilerDefault};

void check_curve(const OutsideBridge& bridge, Origin origin, float value_c) {
    const CurveOutside curve = bridge.curve();
    CHECK(curve.origin == origin);
    if (std::isnan(value_c)) {
        CHECK(std::isnan(curve.value_c));
    } else {
        CHECK(curve.value_c == value_c);
    }
}

TEST_CASE("curve: a lost value of the boiler counts for 4 hours, then 0 degrees (decision 1)") {
    for (const OutsideSource source : kOfBoiler) {
        CAPTURE(static_cast<int>(source));
        OutsideBridge bridge(Deviations{});
        bridge.update(1000, source, 7.0F);
        bridge.update(2000, source, kNan);
        check_curve(bridge, Origin::Last, 7.0F);
        bridge.update(2000 + kHoldMs - 1, source, kNan);
        check_curve(bridge, Origin::Last, 7.0F);
        bridge.update(2000 + kHoldMs, source, kNan);
        check_curve(bridge, Origin::Assumed, 0.0F);
        bridge.update(3000, source, kNan);  // 49.7 days later
        check_curve(bridge, Origin::Assumed, 0.0F);
        bridge.update(4000, source, -3.0F);
        check_curve(bridge, Origin::Live, -3.0F);
    }
}

TEST_CASE("curve: before the first settings pass there is no outside temperature") {
    check_curve(OutsideBridge(Deviations{}), Origin::None, kNan);
}

TEST_CASE("curve: a value of the boiler that never came since the start leaves the heating off (decision 1)") {
    for (const OutsideSource source : kOfBoiler) {
        CAPTURE(static_cast<int>(source));
        OutsideBridge bridge(Deviations{});
        for (const std::uint32_t now_ms : {1000U, 1000U + kHoldMs, 1000U + (10 * kHoldMs)}) {
            bridge.update(now_ms, source, kNan);
            check_curve(bridge, Origin::None, kNan);
        }
        OutsideBridge reduced(Deviations{});  // a start without network changes nothing for the boiler
        reduced.leave_out_network(true);
        reduced.update(1000, source, kNan);
        check_curve(reduced, Origin::None, kNan);
        reduced.update(2000, source, 7.0F);
        reduced.update(3000, source, kNan);
        check_curve(reduced, Origin::Last, 7.0F);
    }
}

TEST_CASE("curve: only the boiler's own value stands in for the boiler's value (decision 1)") {
    struct Row {
        OutsideSource before;
        bool is_of_boiler;
    };
    // With the vendor's weather service the boiler's value is in use (decision 65).
    for (const Row& row : {Row{OutsideSource::External, false}, Row{OutsideSource::Pushed, false},
                           Row{OutsideSource::WeatherApi, false}, Row{OutsideSource::OpenWeatherMap, false},
                           Row{OutsideSource::Diyless, true}, Row{OutsideSource::Boiler, true}}) {
        CAPTURE(static_cast<int>(row.before));
        for (const std::uint32_t gap_ms : {1000U, 2 * kHoldMs}) {
            OutsideBridge bridge(Deviations{});
            bridge.update(1000, OutsideSource::BoilerDefault, 5.0F);
            bridge.update(2000, row.before, 7.0F);
            bridge.update(3000, row.before, kNan);
            bridge.update(3000 + gap_ms, OutsideSource::BoilerDefault, kNan);
            if (!row.is_of_boiler) {
                check_curve(bridge, Origin::None, kNan);
            } else if (gap_ms < kHoldMs) {
                check_curve(bridge, Origin::Last, 7.0F);
            } else {
                check_curve(bridge, Origin::Assumed, 0.0F);
            }
        }
    }
    OutsideBridge asked(as_the_original());  // the service itself: its value is not the boiler's
    asked.update(1000, OutsideSource::Diyless, 7.0F);
    asked.update(2000, OutsideSource::Boiler, kNan);
    check_curve(asked, Origin::None, kNan);
}
constexpr BoilerOutside kTenDegrees{.value_c = 10.0F, .valid = true, .usable = true, .has_sensor = true};
constexpr BoilerOutside kInvalid{.value_c = 0.0F, .valid = false, .usable = true, .has_sensor = true};
constexpr BoilerOutside kGivenUp{.value_c = 10.0F, .valid = true, .usable = false, .has_sensor = true};
constexpr BoilerOutside kOpenWire{.value_c = -50.0F, .valid = true, .usable = true, .has_sensor = true};
constexpr BoilerOutside kNoSensor{.value_c = 0.0F, .valid = true, .usable = true, .has_sensor = false};
// The curve of the default settings.
constexpr float kFlowAtTenC = 42.0F;
constexpr float kFlowAtZeroC = 54.0F;

/// The heating curve with the source of a new thermostat, directly after a start.
struct CurveRig : ControlRig {
    explicit CurveRig(const BoilerOutside& boiler, const Deviations& deviations = {}) : ControlRig(deviations) {
        settings.heating.mode = HeatingMode::Heat;
        settings.heating.algorithm = Algorithm::Curve;
        settings.sensors.outside_source = OutsideSource::BoilerDefault;
        readings.boiler = boiler;
        builtin.temperature_c = 18.0;
        passes(30);
    }
    void boiler_says(const BoilerOutside& boiler) {
        readings.boiler = boiler;
        passes(5);
    }
    [[nodiscard]] Origin origin() const { return sensors.orders().curve_outside.origin; }
    [[nodiscard]] float flow_c() const { return controller.flow_setpoint(); }
};

TEST_CASE("curve, outside sensor of the boiler lost: 4 hours with the last value, then as at 0 degrees") {
    for (const BoilerOutside& lost : {kInvalid, kGivenUp, kOpenWire}) {
        CAPTURE(lost.value_c);
        CurveRig rig(kTenDegrees);
        CHECK(rig.flow_c() == kFlowAtTenC);
        rig.boiler_says(lost);
        CHECK(std::isnan(rig.sensors.orders().outside_c));  // shown and given to Hybrid as unknown
        CHECK(rig.origin() == Origin::Last);
        CHECK(rig.flow_c() == kFlowAtTenC);
        CHECK(rig.requests().heating);
        rig.pass(kHoldMs);
        rig.passes(30);  // the built-in sensor has to answer again after the jump of the clock
        CHECK(rig.origin() == Origin::Assumed);
        CHECK(rig.flow_c() == kFlowAtZeroC);
        CHECK(rig.requests().heating);
        rig.boiler_says(kTenDegrees);
        CHECK(rig.origin() == Origin::Live);
        CHECK(rig.flow_c() == kFlowAtTenC);
    }
}

TEST_CASE("curve, outside sensor of the boiler lost: a warm room still ends the heating") {
    CurveRig rig(kTenDegrees);
    rig.boiler_says(kInvalid);
    CHECK(rig.requests().heating);
    for (const std::uint32_t later_ms : {1000U, kHoldMs}) {
        rig.pass(later_ms);
        rig.builtin.temperature_c = 25.0;
        rig.passes(1200);
        CHECK_FALSE(rig.requests().heating);
        rig.builtin.temperature_c = 18.0;
        rig.passes(1200);
        CHECK(rig.requests().heating);
    }
}

TEST_CASE("curve, a boiler without an outside sensor: no heating, also hours later") {
    for (const BoilerOutside& boiler : {kNoSensor, kInvalid, kGivenUp, kOpenWire}) {
        CAPTURE(boiler.value_c);
        CurveRig rig(boiler);
        for (int hour = 0; hour < 10; ++hour) {
            CHECK(rig.origin() == Origin::None);
            CHECK_FALSE(rig.requests().heating);
            rig.pass(kHoldMs / 4);
            rig.passes(5);
        }
    }
}

TEST_CASE("curve, without the switch the heating goes off with the boiler's value, as in the original") {
    Deviations deviations;
    deviations.lost_boiler_value_bridged = false;
    CurveRig rig(kTenDegrees, deviations);
    CHECK(rig.requests().heating);
    rig.boiler_says(kInvalid);
    CHECK(rig.origin() == Origin::None);
    CHECK_FALSE(rig.requests().heating);
}

}  // namespace
