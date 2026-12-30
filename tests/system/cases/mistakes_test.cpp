// The simulation is worth something only if its rules catch faults. Every fault that can be planted in the stand-in has
// a short run here that must show it, and the same run must be clean without the fault.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <vector>

#include "controllers.h"
#include "random_scenario.h"
#include "reducer.h"
#include "simulation.h"

namespace ot3::sim {
namespace {

constexpr int kCoarseTickMs = 1000;  // for long runs in which single words do not matter; the gate must stay quick

Scenario minutes(int count) {
    Scenario scenario;
    scenario.start_unix_s = 1799918400;  // 14 January 2027, 10:20 local time
    scenario.duration_ms = count * kMinuteMs;
    return scenario;
}

struct Case {
    Mistake mistake;
    Rule rule;
    Scenario scenario;
};

std::vector<Case> cases() {
    constexpr std::int64_t kMin = kMinuteMs;
    const Scenario cold = minutes(30).at(0, Knob::RoomStartC, 15);
    Scenario wrap = cold;
    wrap.counter_start_ms = 0U - 60'300U;  // one of the phases in which the deadline falls on the wrap
    const Scenario curve = Scenario{cold}.at(0, Knob::Algorithm, 1);
    const Scenario curve_from_network = minutes(300)
                                            .at(0, Knob::TickMs, kCoarseTickMs)
                                            .at(0, Knob::RoomStartC, 12)
                                            .at(0, Knob::LossWPerK, 400)
                                            .at(0, Knob::OutsideMeanC, -8)
                                            .at(0, Knob::Algorithm, 1)
                                            .at(0, Knob::OutsideSource, 2)
                                            .at(10 * kMin, Knob::OutsidePushFault, 1);
    return {
        {Mistake::HeatsWhenOff, Rule::OffNeverHeats,
         Scenario{cold}.at(0, Knob::Mode, 0).at(0, Knob::HeatOnFailure, 1).at(kMin, Knob::BuiltinFault, 1)},
        {Mistake::SetpointAboveMaximum, Rule::SetpointWithinLimits, Scenario{cold}.at(0, Knob::ChMaxC, 45)},
        {Mistake::SetpointNotANumber, Rule::SetpointWithinLimits, Scenario{curve}.at(0, Knob::BoilerOutside, 2)},
        {Mistake::HeatingWithoutSetpoint, Rule::HeatingNeedsSetpoint, Scenario{cold}.at(0, Knob::Mode, 0)},
        {Mistake::SensorLossIgnored, Rule::RoomFallback, Scenario{cold}.at(10 * kMin, Knob::BuiltinFault, 1)},
        {Mistake::FailureNeverEnds, Rule::LockoutEnds,
         Scenario{cold}.at(5 * kMin, Knob::BuiltinFault, 1).at(15 * kMin, Knob::BuiltinFault, 0)},
        {Mistake::ManualNeedsRoom, Rule::RoomFallback,
         Scenario{cold}.at(0, Knob::Mode, 2).at(0, Knob::BuiltinFault, 1)},
        {Mistake::LinkLossIgnored, Rule::LinkFallback, Scenario{cold}.at(5 * kMin, Knob::Line, 1)},
        {Mistake::OutsideLossIgnored, Rule::OutsideFallback, curve_from_network},
        {Mistake::CurveGivesUp, Rule::ColdRoomGetsHeat, curve_from_network},
        {Mistake::LockoutNeverEnds, Rule::LockoutEnds,
         minutes(40).at(0, Knob::Algorithm, 3).at(5 * kMin, Knob::TargetC, 15).at(6 * kMin, Knob::TargetC, 24)},
        {Mistake::LinkStopsAtWrap, Rule::MessagesFlow, wrap},
        {Mistake::LinkStopsAfterRestart, Rule::MessagesFlow, Scenario{cold}.at(10 * kMin, Knob::RestartS, 0)},
        {Mistake::HeatingBitStuck, Rule::MessagesTellTheState,
         Scenario{cold}.at(0, Knob::TargetC, 10).at(5 * kMin, Knob::TargetC, 21)},
        {Mistake::ColdRoomIgnored, Rule::ColdRoomGetsHeat,
         minutes(240)
             .at(0, Knob::TickMs, kCoarseTickMs)
             .at(0, Knob::RoomStartC, 25)
             .at(0, Knob::TargetC, 15)
             .at(200 * kMin, Knob::TargetC, 28)},
        {Mistake::WarmRoomIgnored, Rule::WarmRoomStops,
         minutes(40)
             .at(0, Knob::RoomStartC, 25)
             .at(0, Knob::TargetC, 18)
             .at(0, Knob::Algorithm, 2)
             .at(0, Knob::ChMinC, 40)},
        {Mistake::ZeroAtTheStart, Rule::RoomFallback,
         Scenario{cold}.at(0, Knob::BuiltinFault, 1).at(kMin, Knob::BuiltinFault, 0)},
        {Mistake::HotWaterRangeIgnored, Rule::HotWaterAsWanted, Scenario{cold}.at(0, Knob::BoilerHotHighestC, 55)},
    };
}

TEST_CASE("every planted fault breaks its rule, and the same run is clean without it") {
    const std::vector<Case> all = cases();
    REQUIRE(all.size() == static_cast<std::size_t>(Mistake::Count) - 1);
    for (const Case& planted : all) {
        CAPTURE(name_of(planted.mistake));
        const RunResult with = run(planted.scenario, stand_in({.mistake = planted.mistake}));
        CHECK_MESSAGE(std::ranges::count(with.violations, planted.rule, &Violation::rule) >= 1,
                      "found instead: ", text_of(with.violations));
        const RunResult without = run(planted.scenario, stand_in({.mistake = Mistake::None}));
        CHECK_MESSAGE(without.violations.empty(), text_of(without.violations), without.last_minutes);
    }
}

TEST_CASE("a failing run with many events is reduced to a few") {
    constexpr std::uint64_t kSeed = 54;  // people switch to off, and a sensor fails later
    const RandomPlan plan{.duration_ms = kHourMs, .disturbances_per_day = 240, .tick_ms = kCoarseTickMs};
    const Scenario failing = random_scenario(kSeed, plan);
    const StillFails fails = breaks_rule(stand_in({.mistake = Mistake::HeatsWhenOff}), Rule::OffNeverHeats);
    REQUIRE(failing.events.size() > 50);
    REQUIRE(fails(failing));
    constexpr std::size_t kMostRuns = 200;
    const ReducedScenario reduced = reduce(failing, fails, kMostRuns);
    CAPTURE(to_text(reduced.scenario));
    CHECK(fails(reduced.scenario));
    CHECK(reduced.scenario.events.size() <= 5);
    CHECK(reduced.scenario.duration_ms <= 20 * kMinuteMs);
    CHECK(reduced.runs <= kMostRuns);
}

}  // namespace
}  // namespace ot3::sim
