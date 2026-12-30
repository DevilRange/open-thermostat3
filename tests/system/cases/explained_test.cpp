// What another integral or another memory of Hybrid explains, and in which direction. Without a simulated house.
#include "explained.h"

#include <doctest/doctest.h>

#include <string>

#include "burner_memory.h"
#include "flow_bounds.h"
#include "thermostat_port.h"
#include "trim_note.h"
#include "truth.h"

namespace ot3::sim {
namespace {

constexpr float kTargetC = 21.0F;
constexpr float kDesignC = 55.0F;
constexpr float kOutsideC = 5.0F;

Truth truth_with(Algorithm algorithm) {
    Truth truth;
    truth.tick_ms = 1000;
    truth.settings.algorithm = algorithm;
    truth.settings.room_setpoint_c = kTargetC;
    truth.settings.kp = 10.0F;
    truth.settings.pid_floor_c = 35.0F;
    return truth;
}

ThermostatState pid(bool heating, float integral_c) {
    ThermostatState state;
    state.heating = heating;
    state.room_c = kTargetC;
    state.integral_c = integral_c;
    state.flow_setpoint_c = heating ? integral_c : static_cast<float>(kIdleFlowC);
    return state;
}

TEST_CASE("only the side with the higher integral may heat while the other is at its floor") {
    const Truth truth = truth_with(Algorithm::Pid);
    CHECK(floor_explains(truth, pid(true, 36), pid(false, 34), 0.1));
    CHECK(floor_explains(truth, pid(false, 34), pid(true, 36), 0.1));
    CHECK_FALSE(floor_explains(truth, pid(true, 36), pid(false, 38), 0.1));
    CHECK_FALSE(floor_explains(truth, pid(false, 38), pid(true, 36), 0.1));
    CHECK_FALSE(floor_explains(truth, pid(true, 45), pid(false, 43), 0.1));  // both are far above the floor
}

ThermostatState hybrid(float trim_k) {
    ThermostatState state;
    state.heating = true;
    state.room_c = kTargetC;
    state.hybrid_phase = HybridPhase::Heats;
    state.hybrid.design_flow_c = kDesignC;
    state.hybrid.outside_short_c = kOutsideC;
    state.hybrid.outside_long_c = kOutsideC;
    state.hybrid.trim_k = trim_k;
    return state;
}

TEST_CASE("another trim explains a flow only in its own direction") {
    const Truth truth = truth_with(Algorithm::Hybrid);
    const FlowApart warmer = explained_by_memory(truth, hybrid(1), hybrid(4), 0.0);
    CHECK(warmer.lowest_k == doctest::Approx(0));
    CHECK(warmer.highest_k == doctest::Approx(3));
    const FlowApart colder = explained_by_memory(truth, hybrid(4), hybrid(1), 0.0);
    CHECK(colder.lowest_k == doctest::Approx(-3));
    CHECK(colder.highest_k == doctest::Approx(0));
}

/// Its steady water is such that the demand of the curve is this share of the full load (spec 04, 4.11).
ThermostatState with_load(HybridPhase phase, double load) {
    constexpr double kEmitterBaseC = 27.0;
    const double demand_c =
        hybrid_curve_flow(static_cast<double>(kTargetC), static_cast<double>(kDesignC), static_cast<double>(kOutsideC));
    ThermostatState state = hybrid(0);
    state.hybrid_phase = phase;
    state.hybrid.steady_flow_c = static_cast<float>(kEmitterBaseC + (demand_c - kEmitterBaseC) / load);
    return state;
}

TEST_CASE("one side may pulse while the other burns on only near the limits of pulsing") {
    const Truth truth = truth_with(Algorithm::Hybrid);
    const auto explains = [&truth](double pulsing, double burning) {
        const ThermostatState pulses = with_load(HybridPhase::Pulses, pulsing);
        const ThermostatState burns = with_load(HybridPhase::Heats, burning);
        const bool result = load_explains(truth, pulses, burns);
        CHECK(result == load_explains(truth, burns, pulses));
        return result;
    };
    CHECK(explains(0.7, 0.95));
    CHECK(explains(0.88, 0.88));
    CHECK_FALSE(explains(0.7, 0.7));    // it should have begun to pulse long ago
    CHECK_FALSE(explains(0.97, 0.97));  // it should have ended the pulses long ago
}

ThermostatState resting_at(float room_c, float trim_k) {
    ThermostatState state = hybrid(trim_k);
    state.heating = false;
    state.hybrid_phase = HybridPhase::Rests;
    state.room_c = room_c;
    return state;
}

/// Spec 04, H3: while it is too warm after a start or a setback the trim falls only down to 0.
TEST_CASE("the trim stands still from a start until the room was as cold as its target once") {
    Truth truth = truth_with(Algorithm::Hybrid);
    truth.settings.mode = HeatingMode::Heat;
    truth.running_ms = kHourMs;
    const auto speed_of = [&truth](TrimNote& note, const ThermostatState& state) {
        note.update(truth, state);
        return note.speed(truth, state);
    };
    const ThermostatState warm = resting_at(kTargetC + 1.0F, -1.0F);
    const ThermostatState cold = resting_at(kTargetC - 1.0F, -1.0F);
    TrimNote note{true};
    CHECK(speed_of(note, warm) == doctest::Approx(0));
    CHECK(speed_of(note, resting_at(kTargetC + 1.0F, 1.0F)) < 0.0);
    CHECK(speed_of(note, cold) > 0.0);
    CHECK(speed_of(note, warm) < 0.0);
    truth.settings.room_setpoint_c = kTargetC - 1.0F;
    CHECK(speed_of(note, warm) == doctest::Approx(0));
    truth.settings.room_setpoint_c = kTargetC;
    CHECK(speed_of(note, warm) < 0.0);
    TrimNote original{false};
    CHECK(speed_of(original, warm) < 0.0);
}

TEST_CASE("the reach assist lifts the curve only up to the highest flow that Hybrid may learn") {
    const Truth truth = truth_with(Algorithm::Hybrid);
    ThermostatState state = hybrid(0);
    state.hybrid.design_flow_c = 60.0F;
    state.hybrid.assist_k = 30.0F;  // the learned flow has risen by 5 K since
    CHECK(hybrid_curve(truth, state) ==
          doctest::Approx(hybrid_curve_flow(static_cast<double>(kTargetC), 85.0, static_cast<double>(kOutsideC))));
}

/// Random day 1048 of 2026-12-30: the room was settled at once, and the guard began at the demand of the last pass.
TEST_CASE("the condensing guard may begin at a demand from just before the room was settled, not at any other") {
    const auto found_at = [](double below_k) {
        Truth truth = truth_with(Algorithm::Hybrid);
        truth.link_good_ms = kDayMs;
        truth.flame = true;
        truth.water_c = 60.0;
        truth.return_c = 56.0;
        BurnerMemory memory;
        ThermostatState state = hybrid(0);
        state.room_c = kTargetC + 0.4F;
        std::string found;
        for (truth.now_ms = 0; truth.now_ms < 10 * kMinuteMs; truth.now_ms += truth.tick_ms) {
            found += memory.check(truth, state);
        }
        CHECK(found.empty());
        state.hybrid.guard_c = static_cast<float>(hybrid_demand(truth, state) - below_k);
        state.room_c = kTargetC;
        return memory.check(truth, state);
    };
    CHECK(found_at(0.5).empty());  // it begins with its first step
    CHECK_FALSE(found_at(3.0).empty());
}

}  // namespace
}  // namespace ot3::sim
