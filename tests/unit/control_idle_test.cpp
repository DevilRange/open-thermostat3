// When heating is off although chMin is set (K05).
#include <doctest/doctest.h>

#include "heating_rig.h"
#include "original_behaviour.h"
#include "ot3/fallback_limits.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::change_limits;
using ot3::test::HeatingRig;
using ot3::test::only;

TEST_CASE("K05: chMin 40 lifts every low request, but not an off of the PID, of Hybrid or of a lost link") {
    struct Case {
        HeatingMode mode;
        Algorithm algorithm;
        float room_c;
        float low_flow_c;  // of the curve, of constant flow and of manual mode; Hybrid says 10
        bool link_lost;
        bool heats_in_original;
        bool heats;
    };
    constexpr float kCold = 18.0F;
    constexpr float kWarm = 26.0F;
    for (const Case& expected : {
             Case{HeatingMode::Heat, Algorithm::Curve, kCold, 4.0F, false, true, true},
             Case{HeatingMode::Heat, Algorithm::Curve, kWarm, 4.0F, false, false, false},
             Case{HeatingMode::Heat, Algorithm::ConstantFlow, kCold, 5.0F, false, true, true},
             Case{HeatingMode::Heat, Algorithm::ConstantFlow, kWarm, 5.0F, false, false, false},
             Case{HeatingMode::Manual, Algorithm::Pid, kCold, 5.0F, false, true, true},
             Case{HeatingMode::Manual, Algorithm::Pid, kWarm, 0.0F, false, true, true},
             Case{HeatingMode::Heat, Algorithm::Pid, kWarm, 5.0F, false, true, false},
             Case{HeatingMode::Heat, Algorithm::Hybrid, kWarm, 5.0F, false, true, false},
             Case{HeatingMode::Manual, Algorithm::Pid, kCold, 50.0F, true, true, false},
         }) {
        CAPTURE(static_cast<int>(expected.mode));
        CAPTURE(static_cast<int>(expected.algorithm));
        CAPTURE(expected.room_c);
        for (const bool repaired : {false, true}) {
            HeatingRig rig(expected.mode, expected.algorithm,
                           repaired ? only(&Deviations::idle_is_off) : as_the_original());
            rig.hybrid.flow_c = 10.0F;
            rig.settings.heating.band.curve_offset_c = expected.low_flow_c;
            rig.settings.heating.band.curve_slope = 0.0F;
            rig.settings.heating.manual_setpoint_c = expected.low_flow_c;
            change_limits(rig, 40.0F, 0.0F);
            rig.link_state.lost = expected.link_lost;
            rig.passes_with_room(3, expected.room_c);
            const bool heats = repaired ? expected.heats : expected.heats_in_original;
            CHECK(rig.controller.flow_setpoint() == (heats ? 40.0F : 10.0F));
        }
    }
}

TEST_CASE("K05: chMin 40, the fail-safe setpoint is a request and is lifted too") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Pid);
    rig.settings.heating.heat_on_sensor_failure = true;
    rig.settings.heating.sensor_failure_setpoint_c = 5.0F;
    change_limits(rig, 40.0F, 0.0F);
    rig.passes_with_room(1, 18.0F);
    rig.pass(fallback::kPushedLimitMs + 1000);
    CHECK(rig.room().failed);
    CHECK(rig.controller.flow_setpoint() == 40.0F);
    CHECK(rig.requests().heating);
}

TEST_CASE("K05: with chMin the PID goes off in a warm room and heats again at chMin") {
    for (const bool repaired : {false, true}) {
        HeatingRig rig(HeatingMode::Heat, Algorithm::Pid, repaired ? Deviations{} : as_the_original());
        rig.settings.heating.pid = {.kp = 20.0F, .ki = 0.0F};
        rig.settings.heating.room_filter_factor = 1.0F;
        change_limits(rig, 37.0F, 56.0F);
        rig.passes_with_room(2, 23.0F);
        CHECK(rig.requests().heating == !repaired);
        CHECK(rig.controller.flow_setpoint() == (repaired ? 10.0F : 37.0F));
        rig.controller.restore_integral(10.0F);
        rig.passes_with_room(1, 20.9F);
        CHECK(rig.requests().heating);
        CHECK(rig.controller.flow_setpoint() == 37.0F);
    }
}

TEST_CASE("K05: with chMin 40 the frost protection of Hybrid still ends in mode off") {
    HeatingRig rig(HeatingMode::Off, Algorithm::Hybrid);
    change_limits(rig, 40.0F, 0.0F);
    rig.hybrid.flow_c = 35.0F;
    rig.passes_with_room(1, 4.0F);
    CHECK(rig.controller.flow_setpoint() == 40.0F);
    CHECK(rig.requests().heating);
    rig.hybrid.flow_c = 10.0F;
    rig.passes_with_room(1, 4.0F);
    CHECK(rig.controller.flow_setpoint() == 10.0F);
    CHECK_FALSE(rig.requests().heating);
}

}  // namespace
