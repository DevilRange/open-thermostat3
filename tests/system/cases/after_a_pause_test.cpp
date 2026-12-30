// What a thermostat remembers over a pause: a lost link, another algorithm, manual mode, a failed sensor. Random days
// 58, 104, 126, 233, 304, 322 and 874 of 2026-12-30 showed that the rules had forgotten it, or expected the next answer
// at once. Next to each stands a mistake that they still have to find.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>

#include "controllers.h"
#include "simulation.h"
#include "tampered.h"

namespace ot3::sim {
namespace {

constexpr std::int64_t kBackMs = 10 * kSecondMs;  // longer than the rules wait after a pause
constexpr double kHybrid = 3;

Scenario hours(double count) {
    Scenario scenario;
    scenario.start_unix_s = 1799918400;  // 14 January 2027, 10:20 local time
    scenario.duration_ms = std::llround(count * static_cast<double>(kHourMs));
    return scenario.at(0, Knob::TickMs, 1000);
}

using Mistake = std::function<void(ThermostatState&)>;

/// The rules find nothing in the real core, and this mistake from `from_ms` on.
void check(const Scenario& scenario, std::int64_t from_ms, const Mistake& mistake, Rule rule = Rule::MemoryFollows) {
    const MakeThermostat core = *controller_by_name("core");
    const RunResult clean = run(scenario, core);
    CHECK_MESSAGE(clean.violations.empty(), text_of(clean.violations));
    const auto from_then_on = [from_ms, &mistake](const Moment& now, ThermostatState& state) {
        if (now.total_ms >= from_ms) {
            mistake(state);
        }
    };
    const RunResult result = run(scenario, tampered(core, {.name = "mistake", .state = from_then_on, .word = {}}));
    CHECK_MESSAGE(std::ranges::count(result.violations, rule, &Violation::rule) > 0,
                  "found instead: ", text_of(result.violations));
}

/// Over the pause the outside temperature rises fast, so the two stages of the short filter are far apart.
Scenario fast_morning() {
    constexpr std::int64_t kBeforeS = 10 * 3600;
    Scenario scenario = hours(13.5);
    scenario.start_unix_s -= kBeforeS;
    return scenario.at(0, Knob::Algorithm, kHybrid)
        .at(0, Knob::OutsideMeanC, 0)
        .at(0, Knob::OutsideSwingK, 15)
        .at(0, Knob::OutsideDriftK, 0);
}

TEST_CASE("Hybrid's outside filters go on after a pause from where they stood") {
    constexpr std::int64_t kNoLinkMs = 12 * kHourMs;
    constexpr std::int64_t kOtherAlgorithmMs = kNoLinkMs + 20 * kMinuteMs;
    const Scenario two_pauses = fast_morning()
                                    .at(kNoLinkMs, Knob::Stm32Silent, 1)
                                    .at(kNoLinkMs + 10 * kMinuteMs, Knob::Stm32Silent, 0)
                                    .at(kOtherAlgorithmMs, Knob::Algorithm, 1)
                                    .at(kOtherAlgorithmMs + 5 * kMinuteMs, Knob::Algorithm, kHybrid);
    check(two_pauses, kOtherAlgorithmMs + 30 * kMinuteMs,
          [](ThermostatState& state) { state.hybrid.outside_short_c -= 1.0F; });
}

TEST_CASE("Hybrid's outside filters begin with a temperature that came") {
    check(hours(0.2).at(0, Knob::Algorithm, kHybrid), 0,
          [](ThermostatState& state) { state.hybrid.outside_short_c -= 5.0F; });
}

TEST_CASE("Hybrid's outside filters are not forgotten without a restart") {
    check(hours(0.2).at(0, Knob::Algorithm, kHybrid), 5 * kMinuteMs, [](ThermostatState& state) {
        state.hybrid.outside_short_c = std::nanf("");
        state.hybrid.outside_long_c = std::nanf("");
    });
}

TEST_CASE("the integral stands still while the sensor has failed") {
    constexpr std::int64_t kBackAtMs = 15 * kMinuteMs;
    const Scenario failed_sensor = hours(0.4)
                                       .at(0, Knob::Algorithm, 0)
                                       .at(5 * kMinuteMs, Knob::BuiltinFault, 1)
                                       .at(kBackAtMs, Knob::BuiltinFault, 0);
    check(failed_sensor, kBackAtMs, [](ThermostatState& state) {
        state.integral_c += 5.0F;
        state.flow_setpoint_c += state.heating ? 5.0F : 0.0F;
    });
}

TEST_CASE("the reach assist begins at 0 after a lost link") {
    constexpr std::int64_t kPauseMs = 3 * kHourMs;
    const Scenario cold = hours(4)
                              .at(0, Knob::Algorithm, kHybrid)
                              .at(0, Knob::OutsideMeanC, -8)
                              .at(0, Knob::RoomStartC, 15)
                              .at(0, Knob::TargetC, 23)
                              .at(0, Knob::LossWPerK, 260)
                              .at(kPauseMs, Knob::Stm32Silent, 1)
                              .at(kPauseMs + 2 * kMinuteMs, Knob::Stm32Silent, 0);
    check(cold, kPauseMs + 10 * kMinuteMs, [](ThermostatState& state) { state.hybrid.assist_k += 1.0F; });
}

TEST_CASE("the limit of the outside temperature follows a new target in the next pass of Hybrid") {
    const Scenario mild = hours(1.2)
                              .at(0, Knob::TickMs, 250)
                              .at(0, Knob::Algorithm, kHybrid)
                              .at(0, Knob::OutsideMeanC, 17)
                              .at(0, Knob::OutsideSwingK, 0)
                              .at(0, Knob::OutsideDriftK, 0)
                              .at(0, Knob::RoomStartC, 19)
                              .at(0, Knob::TargetC, 18);
    const auto stays_off = [](ThermostatState& state) {
        state.hybrid_phase = HybridPhase::Limited;
        state.heating = false;
        state.flow_setpoint_c = static_cast<float>(kIdleFlowC);
    };
    Scenario new_target = mild;
    check(new_target.at(kHourMs + 250, Knob::TargetC, 23), kHourMs, stays_off);
    Scenario other_algorithm = mild;
    other_algorithm.at(kHourMs + 250, Knob::Algorithm, 2)
        .at(kHourMs + kMinuteMs, Knob::TargetC, 23)
        .at(kHourMs + 2 * kMinuteMs + 500, Knob::Algorithm, kHybrid);
    check(other_algorithm, kHourMs + 2 * kMinuteMs, stays_off);
}

TEST_CASE("what a burn has taught comes back after a restart, also in manual mode") {
    const Scenario manual_at_the_start = hours(4.5)
                                             .at(0, Knob::Algorithm, kHybrid)
                                             .at(0, Knob::RoomStartC, 16)
                                             .at(0, Knob::OutsideMeanC, -5)
                                             .at(2 * kHourMs, Knob::Mode, 2)
                                             .at(2 * kHourMs, Knob::ManualC, 30)
                                             .at(3 * kHourMs, Knob::RestartS, 5)
                                             .at(4 * kHourMs, Knob::Mode, 1);
    check(manual_at_the_start, 7 * kHourMs / 2, [](ThermostatState& state) { state.hybrid.steady_flow_c += 5.0F; });
}

TEST_CASE("a flow at its maximum is not taken for the condensing guard") {
    const Scenario low_maximum = hours(3.5)
                                     .at(0, Knob::Algorithm, kHybrid)
                                     .at(0, Knob::RoomStartC, 17)
                                     .at(0, Knob::OutsideMeanC, -8)
                                     .at(0, Knob::ChMaxC, 45)
                                     .at(2 * kHourMs, Knob::ChMaxC, 60);
    check(low_maximum, 5 * kHourMs / 2, [](ThermostatState& state) { state.hybrid.guard_c = 60.0F; });
}

/// From the evening on, without sun: a leaky house, and a maximum that hardly gets it warm.
Scenario cold_and_leaky(double duration_h, double outside_c, double maximum_c) {
    Scenario scenario = hours(duration_h);
    scenario.start_unix_s += 7 * kHourMs / kSecondMs;
    return scenario.at(0, Knob::Algorithm, kHybrid)
        .at(0, Knob::OutsideSource, 2)
        .at(0, Knob::HotWater, 0)
        .at(0, Knob::LossWPerK, 220)
        .at(0, Knob::RoomStartC, 19.8)
        .at(0, Knob::OutsideMeanC, outside_c)
        .at(0, Knob::OutsideSwingK, 0)
        .at(0, Knob::ChMaxC, maximum_c);
}

void guard_far_too_low(ThermostatState& state) {
    state.hybrid.guard_c -= 3.0F;
}

/// Day 57 of the run of 60 days with seed 6: after 9 hours of reach assist the judge expected a curve for 142 degrees,
/// so the guard seemed to begin 25 K too low.
TEST_CASE("the reach assist ends at the highest flow that Hybrid may learn") {
    Scenario long_assist = cold_and_leaky(9, -2, 40);
    long_assist.at(29'000 * kSecondMs, Knob::ChMaxC, 80);
    check(long_assist, 31'000 * kSecondMs, guard_far_too_low);
    Simulation house{long_assist, *controller_by_name("core")};
    float highest_k = 0.0F;
    while (!house.finished()) {
        house.tick();
        highest_k = std::max(highest_k, house.state().hybrid.assist_k);
    }
    CHECK(highest_k == doctest::Approx(85.0 - 55.0));
}

TEST_CASE("the condensing guard may have sunk for a long time before it comes out below the highest setpoint") {
    const Scenario hidden = cold_and_leaky(1.8, -10, 57);
    check(hidden, 5500 * kSecondMs, guard_far_too_low);
    check(hidden, 6000 * kSecondMs, guard_far_too_low);  // when it has been seen already
    check(hidden, 5200 * kSecondMs, [](ThermostatState& state) { state.hybrid.guard_c = 55.0F; });  // far too early
}

TEST_CASE("the curve goes on in the next pass after a failed sensor is back") {
    constexpr std::int64_t kBackAtMs = 2 * kHourMs;
    const Scenario no_outside_value = hours(2.2)
                                          .at(0, Knob::TickMs, 250)
                                          .at(0, Knob::Algorithm, 1)
                                          .at(0, Knob::HeatOnFailure, 1)
                                          .at(0, Knob::OutsideMeanC, -8)
                                          .at(0, Knob::RoomStartC, 17)
                                          .at(0, Knob::OutsideSource, 2)
                                          .at(0, Knob::OutsidePushFault, 1)
                                          .at(kHourMs, Knob::BuiltinFault, 1)
                                          .at(kBackAtMs, Knob::BuiltinFault, 0);
    check(
        no_outside_value, kBackAtMs + kBackMs, [](ThermostatState& state) { state.flow_setpoint_c = 45.0F; },
        Rule::OutsideFallback);
}

TEST_CASE("the room follows a new source from the last value of the old one, however old that is") {
    constexpr std::int64_t kNewSourceMs = 5 * kHourMs;
    const Scenario after_a_lost_network = hours(5.5)
                                              .at(0, Knob::RoomSource, 1)
                                              .at(0, Knob::RoomStartC, 20)
                                              .at(0, Knob::OutsideMeanC, -10)
                                              .at(0, Knob::LossWPerK, 400)
                                              .at(0, Knob::PushPeriodS, 900)
                                              .at(0, Knob::Mode, 0)
                                              .at(kHourMs, Knob::Network, 0)
                                              .at(kNewSourceMs, Knob::RoomSource, 3);
    check(after_a_lost_network, kNewSourceMs + kMinuteMs, [](ThermostatState& state) { state.room_c += 8.0F; });
}

}  // namespace
}  // namespace ot3::sim
