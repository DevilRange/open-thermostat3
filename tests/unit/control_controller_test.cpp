#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include "control_rig.h"
#include "heating_rig.h"
#include "original_behaviour.h"
#include "ot3/fallback_limits.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::change_limits;
using ot3::test::ControlRig;
using ot3::test::HeatingRig;
using ot3::test::only;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

TEST_CASE("control pass: each algorithm heats a cold room") {
    struct Case {
        Algorithm algorithm;
        float flow_c;
    };
    // 21 wanted, 20 in the room, 5 outside
    for (const Case& expected : {Case{Algorithm::Pid, 60.01F}, Case{Algorithm::Curve, 48.0F},
                                 Case{Algorithm::ConstantFlow, 54.0F}, Case{Algorithm::Hybrid, 33.0F}}) {
        HeatingRig rig(HeatingMode::Heat, expected.algorithm);
        rig.hybrid.flow_c = 33.0F;
        rig.passes_with_room(1, 20.0F);
        CHECK(rig.controller.flow_setpoint() ==
              doctest::Approx(static_cast<double>(expected.flow_c)));  // exact values: tests/parity
        CHECK(rig.controller.algorithm_in_use() == expected.algorithm);
        CHECK(rig.requests().heating);
    }
}

TEST_CASE("control pass: once a second, and at once for a new target") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Pid);
    rig.passes_with_room(1, 20.0F);
    const float integral = rig.controller.pid().integral();
    const std::uint32_t last_ms = rig.last_control_ms();
    rig.pass(999);
    CHECK(rig.controller.pid().integral() == integral);
    CHECK(rig.last_control_ms() == last_ms);
    rig.settings.heating.room_setpoint_c = 21.05F;  // a small step waits for the next regular pass
    rig.change_settings();
    rig.pass(0);
    CHECK(rig.controller.pid().integral() == integral);
    CHECK(rig.link_state.room_target_c == 21.05F);
    rig.settings.heating.room_setpoint_c = 22.0F;
    rig.change_settings();
    rig.pass(0);
    CHECK(rig.controller.pid().integral() > integral);
    CHECK(rig.last_control_ms() == rig.now_ms);
}

TEST_CASE("control pass: without a room value a new target does not move the rhythm") {
    for (const Deviations& deviations : {Deviations{}, as_the_original()}) {
        HeatingRig rig(HeatingMode::Heat, Algorithm::Pid, deviations);
        const std::uint32_t last_ms = rig.last_control_ms();
        rig.settings.heating.room_setpoint_c = 25.0F;
        rig.change_settings();
        rig.pass(500);
        CHECK(rig.link_state.room_target_c == 25.0F);
        CHECK(rig.last_control_ms() == last_ms);
        rig.pass(500);
        CHECK(rig.last_control_ms() == rig.now_ms);
    }
}

TEST_CASE("control pass: the band keeps its state when the algorithm changes between curve and constant flow") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Curve);
    rig.passes_with_room(1, 20.0F);
    CHECK(rig.controller.band().heating());
    rig.settings.heating.algorithm = Algorithm::ConstantFlow;
    rig.change_settings();
    rig.passes_with_room(1, 21.1F);  // inside the band, so only the old state can heat
    CHECK(rig.controller.band().heating());
    CHECK(rig.requests().heating);
}

TEST_CASE("control pass: the remote setpoint replaces the own one, an unknown one is ignored") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Pid);
    const auto remote = [&rig](float setpoint_c) {
        for (int i = 0; i < 3; ++i) {
            rig.timing.room_target.on_remote_setpoint(setpoint_c);
        }
        rig.pass();
    };
    remote(18.0F);
    CHECK(rig.link_state.room_target_c == 18.0F);
    remote(0.0F);
    CHECK(rig.link_state.room_target_c == 21.0F);
    rig.settings.heating.room_setpoint_c = kNan;
    rig.change_settings();
    rig.pass();
    CHECK(rig.link_state.room_target_c == 21.0F);
}

TEST_CASE("control pass: a lost link ends heating in every mode") {
    for (const HeatingMode mode : {HeatingMode::Heat, HeatingMode::Manual}) {
        HeatingRig rig(mode, Algorithm::Pid);
        rig.passes_with_room(1, 20.0F);
        CHECK(rig.requests().heating);
        rig.link_state.lost = true;
        rig.passes_with_room(1, 20.0F);
        CHECK(rig.controller.flow_setpoint() == 10.0F);
        CHECK_FALSE(rig.requests().heating);
    }
}

TEST_CASE("control pass: calibration decides before everything else") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Pid);
    rig.hybrid.calibration = true;
    rig.passes_with_room(1, 25.0F);
    CHECK(rig.controller.flow_setpoint() == 65.0F);
    rig.hybrid.calibration_flow_c = 40.0F;  // the cap of the radiators
    rig.passes_with_room(1, 25.0F);
    CHECK(rig.controller.flow_setpoint() == 40.0F);
}

TEST_CASE("control pass: calibration learns of a lost link, and until it stops it decides before that") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Pid);
    rig.passes_with_room(1, 20.0F);
    CHECK_FALSE(rig.hybrid.saw_link_lost);
    rig.hybrid.calibration = true;
    rig.link_state.lost = true;
    rig.passes_with_room(1, 20.0F);
    CHECK(rig.hybrid.saw_link_lost);
    CHECK(rig.controller.flow_setpoint() == 65.0F);
    CHECK_FALSE(rig.requests().heating);
}

TEST_CASE("8.4: Hybrid learns of a lost outside value at once, not the value that the curve goes on with") {
    for (const HeatingMode mode : {HeatingMode::Heat, HeatingMode::Off}) {
        HeatingRig rig(mode, Algorithm::Hybrid);
        rig.passes_with_room(1, 20.0F);
        REQUIRE(rig.hybrid.last_request.has_value());
        CHECK(rig.hybrid.last_request->outside_c == 5.0F);
        rig.now_ms += 961'000;
        rig.passes_with_room(1, 20.0F);
        CHECK(rig.sensors.orders().curve_outside.value_c == 5.0F);
        CHECK(std::isnan(rig.hybrid.last_request->outside_c));
        CHECK(rig.hybrid.last_request->heating_enabled == (mode == HeatingMode::Heat));
    }
}

TEST_CASE("control pass: Hybrid gets its values") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Hybrid);
    rig.passes_with_room(2, 20.0F);
    REQUIRE(rig.hybrid.last_request.has_value());
    CHECK(rig.hybrid.last_request->now_ms == rig.now_ms);
    CHECK(rig.hybrid.last_request->room_c == 20.0F);
    CHECK(rig.hybrid.last_request->target_c == 21.0F);
    CHECK(rig.hybrid.last_request->outside_c == 5.0F);
    CHECK(rig.hybrid.last_request->heating_enabled);
}

TEST_CASE("control pass: Hybrid's frost protection works in mode off, no other algorithm heats there") {
    HeatingRig rig(HeatingMode::Off, Algorithm::Hybrid);
    rig.hybrid.flow_c = 35.0F;
    rig.passes_with_room(1, 4.0F);
    CHECK_FALSE(rig.hybrid.last_request->heating_enabled);
    CHECK(rig.requests().heating);
    CHECK_FALSE(rig.requests().summer);
    rig.hybrid.flow_c = 10.0F;
    rig.passes_with_room(1, 4.0F);
    CHECK_FALSE(rig.requests().heating);
    CHECK(rig.requests().summer);
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Curve, Algorithm::ConstantFlow}) {
        HeatingRig other(HeatingMode::Off, algorithm);
        other.passes_with_room(2, 4.0F);
        CHECK(other.controller.flow_setpoint() == 10.0F);
        CHECK_FALSE(other.requests().heating);
    }
}

TEST_CASE("B19: Hybrid's call ends in the pass in which another algorithm, a failure or manual mode decides") {
    for (const bool repaired : {false, true}) {
        HeatingRig rig(HeatingMode::Off, Algorithm::Hybrid,
                       repaired ? only(&Deviations::hybrid_call_each_pass) : as_the_original());
        change_limits(rig, 40.0F, 0.0F);
        rig.hybrid.flow_c = 35.0F;
        rig.passes_with_room(1, 4.0F);
        CHECK(rig.requests().heating);
        rig.settings.heating.algorithm = Algorithm::Pid;
        rig.change_settings();
        rig.passes_with_room(1, 4.0F);
        CHECK(rig.requests().heating == !repaired);
        CHECK(rig.requests().summer == repaired);
    }
    HeatingRig failed(HeatingMode::Off, Algorithm::Hybrid);
    failed.hybrid.flow_c = 35.0F;
    failed.passes_with_room(1, 4.0F);
    CHECK(failed.requests().heating);
    failed.pass(fallback::kPushedLimitMs + 1000);
    CHECK(failed.room().failed);
    CHECK_FALSE(failed.requests().heating);
}

TEST_CASE("B13: manual mode and the fail-safe heat without any room value") {
    for (const bool repaired : {false, true}) {
        const Deviations deviations = repaired ? only(&Deviations::works_without_room_value) : as_the_original();
        HeatingRig manual(HeatingMode::Manual, Algorithm::Pid, deviations);
        manual.passes(2);
        CHECK(manual.requests().heating == repaired);
        CHECK(manual.controller.flow_setpoint() == (repaired ? 50.0F : 10.0F));
        manual.link_state.lost = true;
        manual.pass();
        CHECK(manual.controller.flow_setpoint() == 10.0F);

        HeatingRig failsafe(HeatingMode::Heat, Algorithm::Pid, deviations);
        failsafe.settings.heating.heat_on_sensor_failure = true;
        failsafe.change_settings();
        failsafe.passes(3, fallback::kPushedLimitMs);
        CHECK(failsafe.room().failed);
        CHECK(failsafe.requests().heating == repaired);
    }
}

TEST_CASE("8.4: without any room value there is no filter, no calibration, no Hybrid and no cooling") {
    for (const HeatingMode mode : {HeatingMode::Off, HeatingMode::Heat, HeatingMode::Cool}) {
        HeatingRig rig(mode, Algorithm::Hybrid);
        change_limits(rig, 40.0F, 0.0F);
        rig.link_state.cooling_supported = true;
        rig.hybrid.calibration = true;
        rig.hybrid.flow_c = 35.0F;
        rig.passes(5);
        CHECK(rig.hybrid.passes == 0);
        CHECK_FALSE(rig.hybrid.last_request.has_value());
        CHECK_FALSE(rig.controller.room().known());
        CHECK(rig.controller.flow_setpoint() == 10.0F);
        CHECK_FALSE(rig.requests().heating);
        CHECK_FALSE(rig.requests().cooling);
    }
}

TEST_CASE("8.4: a sensor that never answers does not heat unless that is wanted") {
    ControlRig rig;
    rig.settings.heating.mode = HeatingMode::Heat;
    rig.settings.sensors.room_source = RoomSource::External;
    rig.passes(200);
    CHECK(rig.room().failed);
    CHECK(rig.sensors.orders().mode.manual);
    CHECK(rig.controller.flow_setpoint() == 10.0F);
    CHECK_FALSE(rig.requests().heating);
}

TEST_CASE("8.4: without any room value the algorithm in use does not change") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Curve);
    rig.passes(3);
    CHECK(rig.controller.algorithm_in_use() == Algorithm::Pid);
    CHECK_FALSE(rig.requests().outside_compensation);
    rig.passes_with_room(1, 20.0F);
    CHECK(rig.requests().outside_compensation);
}

TEST_CASE("B16: new limits reach the PID at once") {
    for (const bool repaired : {false, true}) {
        HeatingRig rig(HeatingMode::Heat, Algorithm::Pid,
                       repaired ? only(&Deviations::bounds_follow_settings) : as_the_original());
        rig.controller.restore_integral(70.0F);
        change_limits(rig, 0.0F, 50.0F);
        rig.pass();
        CHECK(rig.controller.pid().integral() == (repaired ? 50.0F : 70.0F));
        rig.controller.set_boiler_limits({.ch_upper_c = 45, .max_setpoint_c = 80});  // an answer does it in both
        CHECK(rig.controller.pid().integral() == 45.0F);
        rig.controller.set_boiler_limits({.ch_upper_c = 45, .max_setpoint_c = 40});
        CHECK(rig.controller.pid().bounds().upper_c == 40.0F);
        CHECK(rig.controller.limits().cap() == 40);
    }
}

TEST_CASE("cooling: only in its mode, with a boiler that can, and never together with Hybrid's call") {
    HeatingRig rig(HeatingMode::Cool, Algorithm::Pid);
    rig.passes_with_room(1, 25.0F);
    CHECK_FALSE(rig.requests().cooling);
    rig.link_state.cooling_supported = true;
    rig.passes_with_room(1, 25.0F);
    CHECK(rig.requests().cooling);
    CHECK(rig.controller.cooling().level_percent() == 100);
    rig.link_state.lost = true;
    rig.passes_with_room(1, 25.0F);
    CHECK_FALSE(rig.controller.cooling().called());

    HeatingRig frost(HeatingMode::Cool, Algorithm::Hybrid);
    frost.link_state.cooling_supported = true;
    frost.hybrid.flow_c = 35.0F;
    frost.passes_with_room(1, 25.0F);
    CHECK_FALSE(frost.requests().cooling);
}

TEST_CASE("all fixes together: sensor lost in a cold room, chMin set, then everything returns") {
    HeatingRig rig(HeatingMode::Heat, Algorithm::Curve);
    rig.settings.heating.heat_on_sensor_failure = true;
    change_limits(rig, 40.0F, 55.0F);
    rig.passes_with_room(5, 18.0F);
    CHECK(rig.controller.flow_setpoint() == 48.0F);
    rig.pass(fallback::kPushedLimitMs + 1000);  // room and outside value are gone together
    CHECK(rig.controller.flow_setpoint() == 45.0F);
    rig.settings.heating.mode = HeatingMode::Off;
    rig.change_settings();
    rig.pass();
    CHECK(rig.controller.flow_setpoint() == 10.0F);
    CHECK_FALSE(rig.requests().heating);
    rig.settings.heating.mode = HeatingMode::Heat;
    rig.change_settings();
    rig.passes_with_room(1, 18.0F);
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.controller.flow_setpoint() == 48.0F);  // still the last outside value
}

}  // namespace
