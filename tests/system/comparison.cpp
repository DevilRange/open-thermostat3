#include "comparison.h"

#include <algorithm>
#include <list>
#include <sstream>
#include <utility>

#include "judge.h"

namespace ot3::sim {

namespace {

/// The first time in `violation` in which the other side does not break the same rule, not even nearly.
std::optional<std::int64_t> first_alone(const Violation& violation, const std::vector<Violation>& other_side) {
    constexpr std::int64_t kNearlyMs = 10 * kMinuteMs;  // the two sides need not break it in the same minute
    std::int64_t covered_until_ms = violation.at_ms - 1;
    std::int64_t begins_ms = violation.at_ms;
    for (const Violation& other : other_side) {  // in order of time
        if (other.rule == violation.rule && other.at_ms - kNearlyMs <= covered_until_ms + 1) {
            covered_until_ms = std::max(covered_until_ms, other.until_ms + kNearlyMs);
            begins_ms = std::max(violation.at_ms, other.until_ms);
        }
    }
    return covered_until_ms < violation.until_ms ? std::optional{begins_ms} : std::nullopt;
}

/// The part of `violation` that is new.
Violation new_part(Violation violation, std::int64_t begins_ms) {
    if (begins_ms > violation.at_ms) {
        violation.text += " (both since " + std::to_string(violation.at_ms / kSecondMs) + " s, now only the fixed one)";
        violation.at_ms = begins_ms;
    }
    return violation;
}

void append(std::ostringstream& text, std::string_view title, const std::optional<Difference>& difference) {
    if (difference) {
        text << title << " after " << difference->at_ms / kSecondMs << " s: " << difference->text << "\n";
    }
}

}  // namespace

EqualAgain all_equal_after(std::int64_t ms) {
    return {.room_ms = ms, .output_ms = ms, .line_ms = ms, .integral_ms = ms};
}

bool Touches::has(Algorithm algorithm) const {
    switch (algorithm) {
        case Algorithm::Pid:
            return pid;
        case Algorithm::Curve:
            return curve;
        case Algorithm::ConstantFlow:
            return constant_flow;
        case Algorithm::Hybrid:
            return hybrid;
    }
    return false;
}

std::vector<Violation> Comparison::broken() const {
    std::vector<Violation> all = new_violations;
    all.insert(all.end(), kept_violations.begin(), kept_violations.end());
    return all;
}

Outcome Comparison::outcome() const {
    if (side_effect || not_equal_again || !new_violations.empty() || !kept_violations.empty()) {
        return Outcome::Failed;
    }
    return acted && equal_again_seen ? Outcome::Passed : Outcome::NotTested;
}

namespace {

/// The fixed side, with what is known about it so far.
struct Other {
    Other(const Scenario& scenario, const MakeThermostat& make, const FixNote& note, Rooms rooms)
        : simulation{scenario, make, note.memory}, judge{note, rooms} {}

    Simulation simulation;
    Judge judge;
    Comparison result = {};
};

/// Every rule that the fixed side breaks, and whether the original breaks it, too.
void sort_violations(const Simulation& original, Other& fixed) {
    const std::vector<Violation>& before = original.rules().violations();
    const std::vector<Violation>& after = fixed.simulation.rules().violations();
    for (const Violation& violation : after) {
        if (const std::optional<std::int64_t> begins_ms = first_alone(violation, before)) {
            fixed.result.new_violations.push_back(new_part(violation, *begins_ms));
        } else {
            fixed.result.kept_violations.push_back(violation);
        }
    }
    fixed.result.cured = std::ranges::any_of(
        before, [&after](const Violation& violation) { return first_alone(violation, after).has_value(); });
}

}  // namespace

std::vector<Comparison> compare_all(const Scenario& scenario, const MakeThermostat& original,
                                    std::span<const MakeThermostat> fixed, const FixNote& note, Rooms rooms) {
    // The two clocks are those of our tasks. The original takes the time anew wherever it needs it, so between them it
    // would show faults that it does not have. The rules see them in all other runs.
    Scenario one_clock = scenario;
    one_clock.events.insert(one_clock.events.begin(), {.at_ms = 0, .knob = Knob::OneClock, .value = 1.0});
    Simulation left{one_clock, original, note.original_memory};
    std::list<Other> others;  // a simulation stays where it is
    for (const MakeThermostat& make : fixed) {
        Other& other = others.emplace_back(one_clock, make, note, rooms);
        if (rooms == Rooms::Shared) {
            other.simulation.share_room_of(left);
        }
    }
    while (!left.finished()) {
        left.tick();
        for (Other& other : others) {
            other.simulation.tick();
            other.judge.look(left, other.simulation, other.result);
        }
    }
    std::vector<Comparison> results;
    for (Other& other : others) {
        sort_violations(left, other);
        other.result.original = left.recorder().summary();
        other.result.fixed = other.simulation.recorder().summary();
        results.push_back(std::move(other.result));
    }
    return results;
}

Comparison compare(const Scenario& scenario, const MakeThermostat& original, const MakeThermostat& fixed,
                   const FixNote& note, Rooms rooms) {
    return std::move(compare_all(scenario, original, {&fixed, 1}, note, rooms).front());
}

std::string text_of(const Comparison& comparison) {
    std::ostringstream text;
    append(text, "side effect", comparison.side_effect);
    append(text, "not equal again", comparison.not_equal_again);
    if (!comparison.new_violations.empty()) {
        text << "newly broken rules\n" << text_of(comparison.new_violations);
    }
    if (!comparison.kept_violations.empty()) {
        text << "rules that both break\n" << text_of(comparison.kept_violations);
    }
    return text.str();
}

}  // namespace ot3::sim
