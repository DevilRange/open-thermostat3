// Faults planted behind the core with one fix on, after its condition has ended. The comparison must find each of them,
// although this fix leaves another integral or another memory of Hybrid behind (review 2, musts 1 to 3).
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "fix_notes.h"
#include "planted_fault.h"

namespace ot3::sim {
namespace {

void water_of_28(const Moment& /*now*/, ThermostatState& state) {
    constexpr float kWaterC = 28.0F;
    state.flow_setpoint_c = state.heating ? kWaterC : state.flow_setpoint_c;
}

std::vector<Planted> after_a_restart() {
    constexpr std::int64_t kRestartMs = 3 * kHourMs;
    constexpr std::int64_t kFromMs = 6 * kHourMs;
    std::vector<Planted> list;
    for (const std::string bug : {"B78", "B14"}) {
        const Scenario hybrid = cold_house(9, Algorithm::Hybrid).at(kRestartMs, Knob::RestartS, 0);
        const Scenario pid = cold_house(9, Algorithm::Pid).at(kRestartMs, Knob::RestartS, 0);
        list.push_back({bug, "Hybrid pauses 20 of 45 minutes", hybrid, kFromMs, pauses(20, 45)});
        if (bug == "B78") {
            list.push_back({bug, "Hybrid 25 K too hot", hybrid, kFromMs, hotter_by(25.0F)});
            list.push_back({bug, "Hybrid with water of 28 degrees", hybrid, kFromMs, water_of_28});
            // The room of 0 degrees after the restart moves the integral (B03).
            list.push_back({bug, "PID 25 K too hot", pid, kFromMs, hotter_by(25.0F), false, "B03"});
        }
    }
    return list;
}

std::vector<Planted> after_a_lost_sensor() {
    constexpr std::int64_t kFromMs = 4 * kHourMs;
    constexpr std::int64_t kNewLimitMs = 6 * kHourMs;
    const auto lost = [](Algorithm algorithm) {
        return cold_house(8, algorithm).at(kHourMs, Knob::BuiltinFault, 1).at(3 * kHourMs / 2, Knob::BuiltinFault, 0);
    };
    const Scenario hybrid = lost(Algorithm::Hybrid);
    const Scenario outside = cold_house(9, Algorithm::Hybrid)
                                 .at(0, Knob::OutsideSource, 2)
                                 .at(kHourMs, Knob::OutsidePushFault, 1)
                                 .at(3 * kHourMs, Knob::OutsidePushFault, 0);
    std::vector<Planted> list;
    list.push_back({"B04", "Hybrid 5 K too hot", hybrid, kFromMs, hotter_by(5.0F)});
    list.push_back({"B04", "Hybrid pauses 11 of 25 minutes", hybrid, kFromMs, pauses(11, 25)});
    list.push_back({"B04", "PID pauses 90 s of 20 minutes", lost(Algorithm::Pid), kFromMs,
                    [](const Moment& now, ThermostatState& state) {
                        if (now.total_ms % (20 * kMinuteMs) < 90 * kSecondMs) {
                            rest(state);
                        }
                    },
                    true});
    // The integral of the fixed side is 13 K higher from then on, and neither is at a limit.
    list.push_back(
        {"B04", "the flow follows only half of another integral", lost(Algorithm::Pid), kFromMs, hotter_by(-6.5F)});
    list.push_back(
        {"B04", "PID pauses 11 of 25 minutes, far above its floor", lost(Algorithm::Pid), kFromMs, pauses(11, 25)});
    // Shortly after a new limit the integral may get further apart, but only if one side is still held at the old one.
    list.push_back({"B04", "another integral right after a new limit",
                    lost(Algorithm::Pid).at(0, Knob::ChMaxC, 60).at(kNewLimitMs, Knob::ChMaxC, 70),
                    kNewLimitMs + kMinuteMs, [](const Moment& /*now*/, ThermostatState& state) {
                        constexpr float kMoreK = 3.0F;
                        state.integral_c += kMoreK;
                        state.flow_setpoint_c += state.heating ? kMoreK : 0.0F;
                    }});
    list.push_back({"B06", "Hybrid 5 K too hot", outside, 6 * kHourMs, hotter_by(5.0F)});
    list.push_back({"B06", "Hybrid pauses 11 of 25 minutes", outside, 6 * kHourMs, pauses(11, 25)});
    return list;
}

/// While CH min was 40, the burner of the original ran at 40 degrees although Hybrid rested, so it has learned
/// something else (K05). Afterwards both pulse, out of step.
std::vector<Planted> after_idle_with_ch_min() {
    constexpr std::int64_t kChMinGoneMs = 18119 * kSecondMs;
    Scenario scenario = cold_house(11, Algorithm::Hybrid);
    scenario.at(0, Knob::OutsideMeanC, 9).at(0, Knob::RoomStartC, 15).at(0, Knob::TargetC, 19);
    scenario.at(0, Knob::BoilerLowestC, 38).at(0, Knob::BoilerWaitS, 300);
    scenario.at(0, Knob::ChMinC, 40).at(0, Knob::ChMaxC, 40).at(kChMinGoneMs, Knob::ChMinC, 0);
    scenario.at(15380 * kSecondMs, Knob::RestartS, 5);
    const auto every_third_pulse_only = [](const Moment& now, ThermostatState& state) {
        if (now.total_ms % kHourMs >= 20 * kMinuteMs) {
            rest(state);
        }
    };
    return {{"K05", "Hybrid pulses in 20 of 60 minutes only", scenario, kChMinGoneMs, every_third_pulse_only, false,
             "B10"},  // the outside value is steady at night
            {"K05", "Hybrid 5 K too hot", scenario, kChMinGoneMs, hotter_by(5.0F), false, "B10"}};
}

TEST_CASE("a fault after a restart is found, although the integral or the trim stays different") {
    check_found(after_a_restart());
}

TEST_CASE("a fault after a lost sensor is found, although Hybrid has learned something else") {
    check_found(after_a_lost_sensor());
}

TEST_CASE("a fault is found, although Hybrid pulses out of step") {
    check_found(after_idle_with_ch_min());
}

/// The sensor of the PID was away for so long that the integrals are 12 K apart, the higher one in the fixed core.
std::vector<Planted> with_another_integral() {
    const Scenario scenario = cold_house(9, Algorithm::Pid)
                                  .at(0, Knob::HeatOnFailure, 1)
                                  .at(0, Knob::FailureC, 35)
                                  .at(2 * kHourMs, Knob::BuiltinFault, 1)
                                  .at(5 * kHourMs / 2, Knob::BuiltinFault, 0);
    constexpr std::int64_t kFromMs = 6 * kHourMs;
    return {{"B04", "PID 25 K too cold", scenario, kFromMs, hotter_by(-25.0F)},
            {"B04", "PID 5 K too hot", scenario, kFromMs, hotter_by(5.0F)}};
}

/// The outside temperature was away for two hours, so all that Hybrid has learned is different.
std::vector<Planted> with_other_memory() {
    constexpr std::int64_t kFromMs = 6 * kHourMs;
    const Scenario scenario = cold_house(10, Algorithm::Hybrid)
                                  .at(0, Knob::OutsideSource, 2)
                                  .at(kHourMs, Knob::OutsidePushFault, 1)
                                  .at(3 * kHourMs, Knob::OutsidePushFault, 0);
    const Change trim_runs_away = [](const Moment& now, ThermostatState& state) {
        const auto hours = static_cast<float>(now.total_ms - kFromMs) / static_cast<float>(kHourMs);
        state.hybrid.trim_k += hours;
        hotter_by(hours)(now, state);
    };
    const auto stays_in = [](HybridPhase phase) {
        return [phase](const Moment&, ThermostatState& state) {
            rest(state);
            state.hybrid_phase = phase;
        };
    };
    const Change burns_on = [](const Moment&, ThermostatState& state) {
        constexpr float kFlowC = 45.0F;
        state.flow_setpoint_c = state.heating ? state.flow_setpoint_c : kFlowC;
        state.heating = true;
        state.hybrid_phase = HybridPhase::Heats;
    };
    return {{"B06", "the trim runs away by 1 K an hour", scenario, kFromMs, trim_runs_away},
            {"B06", "too warm outside for ever", scenario, kFromMs, stays_in(HybridPhase::Limited)},
            {"B06", "no demand for ever", scenario, kFromMs, stays_in(HybridPhase::Rests)},
            {"B06", "burns on at low load", scenario, kFromMs, burns_on}};
}

/// Without an outside temperature Hybrid regulates by the room alone.
std::vector<Planted> on_the_fallback() {
    const Scenario scenario = cold_house(12, Algorithm::Hybrid)
                                  .at(0, Knob::OutsideSource, 1)
                                  .at(0, Knob::BoilerOutside, 3)  // it has no sensor
                                  .at(2 * kHourMs, Knob::BuiltinFault, 1)
                                  .at(5 * kHourMs / 2, Knob::BuiltinFault, 0);
    return {{"B04", "Hybrid 5 K too hot", scenario, 7 * kHourMs, hotter_by(5.0F)}};
}

/// Only as long as the condition of the fix holds, but the note does not allow this.
std::vector<Planted> while_the_condition_holds() {
    const Scenario no_hot_water =
        cold_house(3, Algorithm::Pid).at(kHourMs, Knob::HotWater, 0).at(2 * kHourMs, Knob::HotWater, 1);
    const Change colder = [](const Moment& now, ThermostatState& state) {
        hotter_by(now.input.settings.hot_water ? 0.0F : -10.0F)(now, state);
    };
    // Without an outside temperature B06 may change the output of the curve and of Hybrid, but not that of the PID.
    constexpr std::int64_t kBackMs = 4 * kHourMs;
    const Scenario no_outside = cold_house(7, Algorithm::Curve)
                                    .at(0, Knob::OutsideSource, 2)
                                    .at(kHourMs, Knob::OutsidePushFault, 1)
                                    .at(5 * kHourMs / 2, Knob::Algorithm, 0)
                                    .at(kBackMs, Knob::OutsidePushFault, 0);
    const Change colder_until_then = [](const Moment& now, ThermostatState& state) {
        hotter_by(now.total_ms < kBackMs ? -10.0F : 0.0F)(now, state);
    };
    const Change other_room = [](const Moment& now, ThermostatState& state) {
        constexpr float kMoreK = 0.5F;
        state.room_c += now.input.settings.hot_water ? 0.0F : kMoreK;
    };
    return {{"B18", "PID 10 K too cold", no_hot_water, kHourMs, colder},
            {"B18", "another room value", no_hot_water, kHourMs, other_room},
            {"B06", "PID 10 K too cold", no_outside, 3 * kHourMs, colder_until_then}};
}

TEST_CASE("a wrong flow is found, although another integral explains a part of it") {
    check_found(with_another_integral());
}

TEST_CASE("a fault is found, although Hybrid remembers something else") {
    check_found(with_other_memory());
}

TEST_CASE("a fault is found without an outside temperature") {
    check_found(on_the_fallback());
}

TEST_CASE("a fault is found while the condition holds, if the note does not allow it") {
    check_found(while_the_condition_holds());
}

TEST_CASE("all fixes together are looked at again, too") {
    const FixNote all = note_for(fix_groups().back());
    CHECK(all.equal_again.room_ms > 0);
    CHECK(all.equal_again.output_ms > 0);
    CHECK(all.equal_again.line_ms > 0);
}

}  // namespace
}  // namespace ot3::sim
