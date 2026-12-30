// What the rules excuse, and the mistakes next to each excuse that they still have to find. Random days 322, 374 and
// 630 of 2026-12-30 showed that the rules were too strict here.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "controllers.h"
#include "simulation.h"
#include "tampered.h"

namespace ot3::sim {
namespace {

constexpr int kTickMs = 1000;

struct Planted {
    std::string name;
    std::function<void(const Moment&, ThermostatState&)> state;
    Rule rule;
};

void rest(ThermostatState& state) {
    state.heating = false;
    state.flow_setpoint_c = static_cast<float>(kIdleFlowC);
}

Scenario hours(double count) {
    Scenario scenario;
    scenario.start_unix_s = 1799918400;  // 14 January 2027, 10:20 local time
    scenario.duration_ms = std::llround(count * static_cast<double>(kHourMs));
    return scenario.at(0, Knob::TickMs, kTickMs);
}

void check(const Scenario& scenario, const std::vector<Planted>& all) {
    const MakeThermostat core = *controller_by_name("core");
    const RunResult clean = run(scenario, core);
    CHECK_MESSAGE(clean.violations.empty(), text_of(clean.violations));
    for (const Planted& planted : all) {
        CAPTURE(planted.name);
        const RunResult result =
            run(scenario, tampered(core, {.name = planted.name, .state = planted.state, .word = {}}));
        CHECK_MESSAGE(std::ranges::count(result.violations, planted.rule, &Violation::rule) > 0,
                      "found instead: ", text_of(result.violations));
    }
}

/// After every short burn Hybrid waits for so long, and says so or not.
auto waits(std::int64_t minutes, bool says_so) {
    return [until_ms = std::int64_t{0}, waited = false, minutes, says_so](const Moment& now,
                                                                          ThermostatState& state) mutable {
        if (state.locked_out && !waited) {
            until_ms = now.total_ms + minutes * kMinuteMs;
        }
        waited = state.locked_out;
        if (now.total_ms < until_ms) {
            rest(state);
            state.locked_out = says_so;
        }
    };
}

/// It stops in the middle of a burn that is neither short nor too warm, and calls it the pause after a short burn.
void pauses_without_reason(const Moment& now, ThermostatState& state) {
    constexpr std::int64_t kEveryMs = 25 * kMinuteMs;
    constexpr std::int64_t kPauseMs = 18 * kMinuteMs;
    if (now.total_ms % kEveryMs < kPauseMs) {
        rest(state);
        state.locked_out = true;
    }
}

TEST_CASE("only the pause after a short burn at the highest setpoint is excused, and only for its time") {
    const Scenario large_boiler = hours(6)
                                      .at(0, Knob::Algorithm, 3)
                                      .at(0, Knob::RoomStartC, 17)
                                      .at(0, Knob::OutsideMeanC, -2)
                                      .at(0, Knob::BoilerLowestKw, 12)
                                      .at(0, Knob::BoilerLowestC, 40)
                                      .at(0, Knob::ChMaxC, 40);
    check(large_boiler, {{"waits for 30 minutes", waits(30, true), Rule::ColdRoomGetsHeat},
                         {"waits for 30 minutes, lock", waits(30, true), Rule::LockoutEnds},
                         {"waits for 14 minutes", waits(14, true), Rule::ColdRoomGetsHeat},
                         {"does not say that it waits", waits(14, false), Rule::ColdRoomGetsHeat}});
    Scenario usual_boiler = large_boiler;
    usual_boiler.at(0, Knob::RoomStartC, 14).at(0, Knob::BoilerLowestKw, 5).at(0, Knob::ChMaxC, 60);
    check(usual_boiler, {{"pauses after a long burn", pauses_without_reason, Rule::ColdRoomGetsHeat}});
}

/// The probe on the wire gave 17 to 21 degrees for a moment; then the boiler's value is chosen, and it has none.
Scenario last_value_of_another_source() {
    return hours(6)
        .at(0, Knob::OutsideMeanC, 21)
        .at(0, Knob::RoomStartC, 15)
        .at(0, Knob::Algorithm, 1)
        .at(0, Knob::OutsideSource, 0)
        .at(kMinuteMs, Knob::OutsideSource, 2)
        .at(0, Knob::OutsidePushFault, 1);
}

TEST_CASE("the curve goes on with the last value that came, not with a warmer one") {
    check(last_value_of_another_source(), {{"a value that is 4 K warmer",
                                            [](const Moment& now, ThermostatState& state) {
                                                const double too_warm_k = 4.0;
                                                const double slope =
                                                    static_cast<double>(now.input.settings.curve_slope);
                                                if (state.heating && now.total_ms > kHourMs) {
                                                    state.flow_setpoint_c += static_cast<float>(slope * too_warm_k);
                                                }
                                            },
                                            Rule::ColdRoomGetsHeat},
                                           {"the last value for 8 hours",
                                            [last_c = 0.0F](const Moment& now, ThermostatState& state) mutable {
                                                if (now.total_ms < 2 * kHourMs) {
                                                    last_c = state.flow_setpoint_c;
                                                } else if (state.heating) {
                                                    state.flow_setpoint_c = last_c;
                                                }
                                            },
                                            Rule::OutsideFallback}});
}

TEST_CASE("the setpoint for a failed sensor counts only while the sensor has failed") {
    constexpr std::int64_t kSubstituteMs = 5 * kHourMs;
    const auto fail_safe = [](const Moment& now, ThermostatState& state) {
        if (state.heating && now.total_ms > kSubstituteMs + 30 * kMinuteMs) {
            state.flow_setpoint_c = now.input.settings.sensor_failure_setpoint_c;
        }
    };
    const Scenario cold = hours(6)
                              .at(0, Knob::OutsideMeanC, 0)
                              .at(0, Knob::RoomStartC, 15)
                              .at(0, Knob::LossWPerK, 400)
                              .at(0, Knob::Algorithm, 1)
                              .at(0, Knob::HeatOnFailure, 1)
                              .at(0, Knob::FailureC, 45)
                              .at(0, Knob::OutsideSource, 2)
                              .at(kMinuteMs, Knob::OutsidePushFault, 1);
    check(cold, {{"it heats with 45", fail_safe, Rule::OutsideFallback},
                 {"it heats with 45 and says that the sensor has failed",
                  [fail_safe](const Moment& now, ThermostatState& state) {
                      fail_safe(now, state);
                      state.room_failed = now.total_ms > kSubstituteMs + 30 * kMinuteMs;
                  },
                  Rule::OutsideFallback}});
    Scenario failed = cold;
    failed.at(kSubstituteMs + 30 * kMinuteMs, Knob::BuiltinFault, 1);
    check(failed, {{"it goes on with the curve",
                    [curve_c = 0.0F](const Moment& /*now*/, ThermostatState& state) mutable {
                        if (state.room_failed && state.heating) {
                            state.flow_setpoint_c = curve_c;
                        } else {
                            curve_c = state.flow_setpoint_c;
                        }
                    },
                    Rule::RoomFallback}});
}

}  // namespace
}  // namespace ot3::sim
