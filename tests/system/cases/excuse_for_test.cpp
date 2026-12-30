// When other faults of the original explain a broken rule, and when not (decision 0006: a rule that the fixed side
// breaks is a failure, whatever the original does).
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "excuse.h"
#include "fix_campaign.h"
#include "situations.h"

namespace ot3::sim {
namespace {

/// B02 is on and the room stays cold, on both sides. On the list for that are B10, B11, B17, B79 and no. 65.
class Case {
public:
    Case() {
        comparison.kept_violations.push_back({.rule = Rule::ColdRoomGetsHeat, .at_ms = 0, .until_ms = 1, .text = ""});
    }

    Comparison comparison;
    OriginalFaults faults{
        .fixes = {}, .faults = {{.rule = Rule::ColdRoomGetsHeat, .bug = "B10", .example = ""}}, .problem = ""};
    std::vector<std::string> added{"B10"};
    bool is_clean = true;
    std::string ends_it;  ///< with this fix alone, too

    [[nodiscard]] Excuse excuse() const {
        const std::vector<Switch> together = switches_named({"B02"});
        return excuse_for({.comparison = comparison,
                           .together = together,
                           .faults = faults,
                           .added = added,
                           .is_clean = is_clean,
                           .holds_with = [this](Rule /*rule*/, std::string_view bug) { return bug == ends_it; }});
    }
    [[nodiscard]] bool is_excused() const { return !excuse().bugs.empty(); }
};

TEST_CASE("a listed fault of the original, proven in the same run, explains a broken rule") {
    CHECK(Case{}.excuse().bugs == std::vector<std::string>{"B10"});
}

TEST_CASE("nothing is explained if the run is not clean with the other fixes, or not equal again") {
    Case not_clean;
    not_clean.is_clean = false;
    CHECK_FALSE(not_clean.is_excused());
    Case not_equal;
    not_equal.comparison.not_equal_again = Difference{.at_ms = 0, .text = "output"};
    CHECK_FALSE(not_equal.is_excused());
    Case side_effect;
    side_effect.comparison.side_effect = Difference{.at_ms = 0, .text = "output"};
    CHECK_FALSE(side_effect.is_excused());
    Case nothing_added;
    nothing_added.added.clear();
    CHECK_FALSE(nothing_added.is_excused());
}

TEST_CASE("a fault that is not on the list explains nothing, although its fix ends it") {
    Case unknown;
    unknown.added = {"B10", "B64"};
    unknown.faults.faults.push_back({.rule = Rule::ColdRoomGetsHeat, .bug = "B64", .example = ""});
    CHECK_FALSE(unknown.is_excused());
    CHECK(unknown.excuse().missing.find("a cold room gets heat | B64") != std::string::npos);
}

/// The fixes in `added` may end a rule by chance: K05 switches off what heats too little.
TEST_CASE("a rule that both sides break needs a listed fault of its own") {
    Case by_chance;
    by_chance.added = {"K05"};
    by_chance.faults.faults = {{.rule = Rule::WarmRoomStops, .bug = "K05", .example = ""}};
    CHECK_FALSE(by_chance.is_excused());
    CHECK(by_chance.excuse().missing.find("a cold room gets heat") != std::string::npos);
    by_chance.ends_it = "B17";
    CHECK(by_chance.excuse().bugs == std::vector<std::string>{"K05", "B17"});
}

TEST_CASE("a rule that only the fixed side breaks needs a place on the list for this fix") {
    Case fresh;
    fresh.comparison.new_violations = fresh.comparison.kept_violations;
    CHECK_FALSE(fresh.is_excused());
    CHECK(fresh.excuse().missing.find("not on the list for this fix") != std::string::npos);
}

/// Review of bf0a5fd7: in these runs the fixes that end everything say nothing about one of the broken rules.
TEST_CASE("the fault behind a rule that both sides break is named in the real core") {
    const auto cause_in = [](std::string_view situation, Algorithm algorithm, const std::string& bug) {
        std::vector<Situation> list = situations(algorithm, 1000);
        std::erase_if(list, [situation](const Situation& each) { return each.name != situation; });
        REQUIRE(list.size() == 1);
        const FixResult result = try_fixes(switches_named({bug}), list, 1);
        CHECK_MESSAGE(result.by_listed_faults == 1, text_of(result));
        return result.listed_faults;
    };
    CHECK(cause_in("pushed value at the moment when the counter is 0", Algorithm::Curve, "B64").contains("B10"));
    CHECK(cause_in("changing limits", Algorithm::Pid, "B79").contains("B17"));
}

/// Without B03 the integral stands far above the new floor, and nothing shows. With it, B16 lets it jump a minute
/// later.
TEST_CASE("a fault that only shows with this fix is looked for on the list") {
    std::vector<Situation> list = situations(Algorithm::Pid, 1000);
    std::erase_if(list, [](const Situation& each) { return each.name != "changing PID floor"; });
    REQUIRE(list.size() == 1);
    list.front().scenario.duration_ms = kHourMs + 10 * kMinuteMs;  // the integral jumps after 3661 s
    const FixResult result = try_fixes(switches_named({"B03"}), list, 1);
    CHECK_MESSAGE(result.failures.empty(), text_of(result));
    CHECK(result.listed_faults.contains("B16"));
}

/// With all fixes on, everything has to be remembered right, and only the other side may do as the original.
TEST_CASE("against all fixes only the side without a fix may remember as the original") {
    for (const std::string bug : {"builtin_needs_reading", "limit_needs_outside", "trim_waits_without_request"}) {
        CAPTURE(bug);
        const FixNote note = note_against_all(switches_named({bug}));
        CHECK(note.memory.room_begins_right);
        CHECK(note.memory.mean_catches_up);
        CHECK(note.memory.trim_waits);
        CHECK(note.original_memory.room_begins_right == (bug != "builtin_needs_reading"));
        CHECK(note.original_memory.mean_catches_up == (bug != "limit_needs_outside"));
        CHECK(note.original_memory.trim_waits == (bug != "trim_waits_without_request"));
    }
}

}  // namespace
}  // namespace ot3::sim
