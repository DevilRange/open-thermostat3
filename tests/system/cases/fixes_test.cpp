// The real core in the simulated house, and its fixes against the original (decision 0006). The large campaigns are in
// system_long: random, situations, fixes, pairs, blame.
#include <doctest/doctest.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "campaign.h"
#include "controllers.h"
#include "fix_campaign.h"
#include "fix_notes.h"
#include "random_scenario.h"
#include "situations.h"

namespace ot3::sim {
namespace {

constexpr int kJobs = 4;
constexpr int kCoarseTickMs = 1000;  // the gate must stay quick; the long program takes 250 ms

std::vector<Situation> named(std::vector<Situation> list, std::string_view part) {
    std::erase_if(list, [part](const Situation& each) { return each.name.find(part) == std::string::npos; });
    return list;
}

TEST_CASE("every switch of the core has its note") {
    std::set<std::string_view> names;
    Fixes fixes = kNoFixes;
    for (const Switch& one : switches()) {
        CHECK(names.insert(one.name).second);
        CHECK_FALSE(one.is_on(fixes));  // not in the table twice
        one.set(fixes, true);
        CHECK(one.is_on(fixes));
    }
    CHECK(names.size() == sizeof(Deviations) + sizeof(hybrid::HybridDeviations));
    CHECK(fix_pairs().size() == (fix_groups().size() - 1) * (fix_groups().size() - 2) / 2);
    CHECK(switches_named({"B06"}).size() == 2);
    CHECK(switches_named({"B13"}).size() == 3);  // with B02 and B47, which it needs
    CHECK(switches_named({"no such fix"}).empty());
}

/// The long part (night.sh) runs all of them, with every algorithm and four times as fine.
TEST_CASE("the core breaks no rule in the fixed situations of up to five hours") {
    std::vector<Situation> list = situations(Algorithm::Curve, kCoarseTickMs);
    std::erase_if(list, [](const Situation& each) { return each.scenario.duration_ms > 5 * kHourMs; });
    REQUIRE(list.size() > 50);
    const std::vector<Failure> failures = check_all(list, *controller_by_name("core"), kJobs);
    CHECK_MESSAGE(failures.empty(), text_of(failures));
}

TEST_CASE("the original against itself: no difference") {
    const std::vector<Situation> list =
        named(situations(Algorithm::Pid, kCoarseTickMs), "sensor lost and back, keeps heating");
    REQUIRE(list.size() == 4);
    const FixResult result = try_fixes({}, list, kJobs);
    CHECK(result.differed == 0);
    CHECK_MESSAGE(result.failures.empty(), text_of(result));
}

/// Pushed values stop, and later the user switches heating off. The original goes on heating (B02). Then heating comes
/// back on, with a sensor that works again.
std::vector<Situation> off_after_a_failure() {
    std::vector<Situation> list;
    for (const Algorithm algorithm : kAlgorithms) {
        Scenario scenario;
        scenario.start_unix_s = 1799918400;  // 14 January 2027, 10:20 local time
        scenario.duration_ms = kHourMs;
        scenario.at(0, Knob::TickMs, kCoarseTickMs).at(0, Knob::Algorithm, static_cast<double>(algorithm));
        scenario.at(0, Knob::RoomSource, 1).at(0, Knob::HeatOnFailure, 1).at(10 * kMinuteMs, Knob::PushedFault, 1);
        scenario.at(25 * kMinuteMs, Knob::Mode, 0).at(35 * kMinuteMs, Knob::PushedFault, 0);
        scenario.at(45 * kMinuteMs, Knob::Mode, 1);
        list.push_back({"off after a failure", scenario});
    }
    return list;
}

TEST_CASE("one fix changes only what its note allows, and is needed") {
    const FixResult result = try_fixes(switches_named({"B02"}), off_after_a_failure(), kJobs);
    CHECK_MESSAGE(result.outcome() == Outcome::Passed, text_of(result));
    CHECK(result.acted == 4);
    CHECK(result.cured == 4);
}

/// All fixes against all but one: what a fix does beside the others.
TEST_CASE("a fix changes only what its note allows when all others are on, too") {
    const FixResult result = try_fixes(switches_named({"B02"}), off_after_a_failure(), kJobs, Against::AllFixes);
    CHECK_MESSAGE(result.outcome() == Outcome::Passed, text_of(result));
    CHECK(result.differed == 4);
    std::vector<Switch> narrow = switches_named({"B02"});
    narrow.front().when = never;
    CHECK(try_fixes(narrow, off_after_a_failure(), kJobs, Against::AllFixes).side_effects == 4);
}

/// Hybrid has switches of its own, and they have to reach it.
/// The 0.0 degrees at the start end the note of B72 (see TrimNote), so the trim falls while the room is too warm.
TEST_CASE("without the fix of B03 the trim may take another way than with all fixes") {
    std::vector<Situation> list =
        named(situations(Algorithm::Hybrid, kCoarseTickMs), "winter day with schedule and showers");
    REQUIRE(list.size() == 1);
    list.front().scenario.duration_ms = 3 * kHourMs;  // the two ways part after 9071 s
    const FixResult result = try_fixes(switches_named({"B03"}), list, kJobs, Against::AllFixes);
    CHECK_MESSAGE(result.failures.empty(), text_of(result));
    CHECK(result.differed == 1);
}

TEST_CASE("a fix of Hybrid acts in the simulated house") {
    Scenario scenario;
    scenario.start_unix_s = 1799918400;
    scenario.duration_ms = 5 * kHourMs;
    scenario.at(0, Knob::TickMs, kCoarseTickMs).at(0, Knob::Algorithm, 3).at(0, Knob::TargetC, 15);
    scenario.at(0, Knob::OutsideMeanC, 2).at(kHourMs, Knob::TargetC, 21);
    scenario.at(kHourMs + 90 * kSecondMs, Knob::TapMinutes, 5);  // hot water interrupts a burn that has just begun
    const FixResult result = try_fixes(switches_named({"B70"}), {{"hot water in a new burn", scenario}}, kJobs);
    CHECK_MESSAGE(result.outcome() == Outcome::Passed, text_of(result));
    CHECK(result.differed == 1);
}

/// A sensor that sends every 5 minutes counts as failed in the original (B47). That hides what the curve does while a
/// new source has no outside temperature yet (B06).
TEST_CASE("a fix that only uncovers another known fault says which one") {
    Scenario scenario;
    scenario.start_unix_s = 1799918400;
    scenario.duration_ms = 75 * kMinuteMs;
    scenario.at(0, Knob::TickMs, kCoarseTickMs).at(0, Knob::Algorithm, 1).at(0, Knob::RoomSource, 1);
    scenario.at(0, Knob::PushPeriodS, 300).at(0, Knob::OutsideSource, 1).at(0, Knob::RoomStartC, 18);
    scenario.at(kHourMs + 200 * kSecondMs, Knob::OutsideSource, 2).at(0, Knob::OutsidePushFault, 1);
    scenario.at(0, Knob::BoilerOutside, 3);  // no outside temperature before either
    // Back before the sensor counts as good again, because then the original shows the fault, too.
    scenario.at(kHourMs + 260 * kSecondMs, Knob::OutsideSource, 1);
    const FixResult result = try_fixes(switches_named({"B47"}), {{"new outside source", scenario}}, kJobs);
    CHECK_MESSAGE(result.outcome() == Outcome::Uncovers, text_of(result));
    CHECK(text_of(result).find("one more of: B06") != std::string::npos);
}

/// The notes know the partners of a fix, so that no campaign runs a combination that no product may have.
TEST_CASE("every group is allowed together, and so are all fixes without it") {
    const auto is_allowed = [](const Fixes& fixes) { return allowed(fixes.core) && allowed(fixes.hybrid); };
    for (const std::vector<Switch>& group : fix_groups()) {
        CAPTURE(group.front().bug);
        CHECK(is_allowed(only_these(group)));
        CHECK(is_allowed(all_but(with_dependents(group))));
    }
}

TEST_CASE("a fix is ok only if every algorithm that it touches was looked at, and no effect is no test") {
    const std::vector<Situation> list = off_after_a_failure();
    const FixResult two = try_fixes(switches_named({"B02"}), {list[0], list[1]}, kJobs);
    CHECK_MESSAGE(two.outcome() == Outcome::NotTested, text_of(two));
    const FixResult none = try_fixes(switches_named({"B83"}), list, kJobs);
    CHECK_MESSAGE(none.outcome() == Outcome::NoEffect, text_of(none));
}

/// The condition of B77c comes true here and is over again, but the outcome is the same with and without it.
TEST_CASE("a fix that never changed anything was not tested") {
    const std::vector<Situation> list =
        named(situations(Algorithm::Hybrid, kCoarseTickMs), "STM32 silent soon after the start, answers after 200");
    REQUIRE(list.size() == 1);
    const FixResult result = try_fixes(switches_named({"B77c"}), list, kJobs);
    CHECK(result.seen_equal_again == 1);
    CHECK(result.differed == 0);
    CHECK_MESSAGE(result.outcome() == Outcome::NotTested, text_of(result));
}

TEST_CASE("a note that is too narrow is noticed") {
    std::vector<Switch> fix = switches_named({"B02"});
    fix.front().when = never;
    CHECK(try_fixes(fix, off_after_a_failure(), kJobs).side_effects == 4);
}

}  // namespace
}  // namespace ot3::sim
