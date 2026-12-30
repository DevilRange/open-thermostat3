// The quick part of the simulation: kept scenarios, the fixed situations and a few random days.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "campaign.h"
#include "controllers.h"
#include "random_scenario.h"
#include "situations.h"

namespace ot3::sim {
namespace {

constexpr int kJobs = 4;
constexpr int kCoarseTickMs = 1000;  // the gate must stay quick; the long program takes 250 ms

bool caught(const std::vector<Failure>& failures, Rule rule) {
    return std::ranges::any_of(failures, [rule](const Failure& failure) {
        return std::ranges::count(failure.violations, rule, &Violation::rule) > 0;
    });
}

std::vector<Situation> kept_scenarios(const std::filesystem::path& folder) {
    std::vector<Situation> kept;
    for (const auto& entry : std::filesystem::directory_iterator{folder}) {
        if (entry.path().extension() != ".txt") {
            continue;
        }
        std::ifstream file{entry.path()};
        const std::string text{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
        const ScenarioOrError read = scenario_from_text(text);
        CAPTURE(entry.path().string());
        REQUIRE_MESSAGE(read.scenario, read.error);
        // The long part (night.sh) runs the longer ones, and all of them with the stand-in, too.
        if (read.scenario->duration_ms <= 10 * kHourMs) {
            kept.push_back({entry.path().filename().string(), *read.scenario});
        }
    }
    return kept;
}

TEST_CASE("kept scenarios break no rule") {
    const std::vector<Situation> kept = kept_scenarios(OT3_SCENARIOS);
    REQUIRE(kept.size() > 15);
    const std::vector<Failure> of_core = check_all(kept, *controller_by_name("core"), kJobs);
    CHECK_MESSAGE(of_core.empty(), text_of(of_core));
}

TEST_CASE("random days break no rule") {
    constexpr int kDays = 2;
    const auto nth = [](int i) {
        const auto seed = static_cast<std::uint64_t>(i) + 1;
        return Situation{"random run, seed " + std::to_string(seed), random_scenario(seed, {.tick_ms = 500})};
    };
    const std::vector<Failure> failures = check_all(kDays, nth, stand_in({.mistake = Mistake::None}), kJobs);
    CHECK_MESSAGE(failures.empty(), text_of(failures));
}

TEST_CASE("faults that random days hardly meet are found by the fixed situations") {
    std::vector<Situation> curve = situations(Algorithm::Curve, kCoarseTickMs);
    std::erase_if(curve, [](const Situation& each) { return !each.name.ends_with("lost for 5 hours"); });
    CHECK(caught(check_all(curve, stand_in({.mistake = Mistake::OutsideLossIgnored}), kJobs), Rule::OutsideFallback));
    CHECK(caught(check_all(curve, stand_in({.mistake = Mistake::CurveGivesUp}), kJobs), Rule::ColdRoomGetsHeat));
}

TEST_CASE("the sweep over the counter wrap finds a deadline that is compared directly") {
    constexpr int kPhases = 40;
    const std::vector<Situation> sweep = wrap_sweep(kPhases);
    CHECK(check_all(sweep, stand_in({.mistake = Mistake::None}), kJobs).empty());
    CHECK(caught(check_all(sweep, stand_in({.mistake = Mistake::LinkStopsAtWrap}), kJobs), Rule::MessagesFlow));
}

}  // namespace
}  // namespace ot3::sim
