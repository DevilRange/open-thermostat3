#include "fix_campaign.h"

#include <algorithm>
#include <functional>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>

#include "core_adapter.h"
#include "excuse.h"

namespace ot3::sim {

namespace {

MakeThermostat core_with(const Fixes& fixes) {
    return [fixes] { return std::make_unique<CoreThermostat>(fixes); };
}

void add(const Comparison& comparison, FixResult& result) {
    ++result.runs;
    result.acted += comparison.acted ? 1 : 0;
    result.seen_equal_again += comparison.equal_again_seen ? 1 : 0;
    result.differed += comparison.differed ? 1 : 0;
    result.side_effects += comparison.side_effect ? 1 : 0;
    result.not_equal_again += comparison.not_equal_again ? 1 : 0;
    result.new_violations += comparison.new_violations.empty() ? 0 : 1;
    result.cured += comparison.cured ? 1 : 0;
    for (std::size_t i = 0; i < comparison.looked_at_ms.size(); ++i) {
        result.looked_at_runs.at(i) += comparison.looked_at_ms.at(i) > 0 ? 1 : 0;
        result.looked_at_hours.at(i) +=
            static_cast<double>(comparison.looked_at_ms.at(i)) / static_cast<double>(kHourMs);
    }
}

}  // namespace

std::vector<std::vector<bool>> conditions_met(const std::vector<Situation>& list, int jobs) {
    std::vector<std::vector<bool>> met(list.size());
    in_parallel(static_cast<int>(list.size()), jobs, [&met, &list](int i) {
        const auto index = static_cast<std::size_t>(i);
        std::vector<bool> once(switches().size(), false);
        for (const Fixes& fixes : {kNoFixes, Fixes{}}) {
            std::vector<Condition> conditions;
            for (const Switch& one : switches()) {
                conditions.push_back(one.when());
            }
            Simulation simulation{list[index].scenario, core_with(fixes)};
            while (!simulation.finished()) {
                simulation.tick();
                for (std::size_t k = 0; k < conditions.size(); ++k) {
                    once[k] = conditions[k](simulation.truth(), simulation.state()) || once[k];
                }
            }
        }
        met[index] = std::move(once);
    });
    return met;
}

std::vector<Situation> runs_that_concern(std::span<const Switch> together, const std::vector<Situation>& list,
                                         const std::vector<std::vector<bool>>& met) {
    std::vector<Situation> chosen;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto is_met = [&met, i](const Switch& one) {
            const auto same = std::ranges::find(switches(), one.name, &Switch::name);
            return met[i][static_cast<std::size_t>(same - switches().begin())];
        };
        const auto fix_acts = [&is_met, together](const Switch& one) {
            const auto needs_it = [&one](const Switch& other) {
                return std::ranges::find(other.needs, one.bug) != other.needs.end();
            };
            if (std::ranges::any_of(together, needs_it)) {
                return true;  // it is only there for another one
            }
            return std::ranges::any_of(together, [&is_met, &one](const Switch& other) {
                return other.bug == one.bug && is_met(other);  // one switch of the fix is enough
            });
        };
        if (std::ranges::all_of(together, fix_acts)) {
            chosen.push_back(list[i]);
        }
    }
    return chosen;
}

Outcome FixResult::outcome() const {
    if (!failures.empty()) {
        return static_cast<std::size_t>(uncovered) == failures.size() ? Outcome::Uncovers : Outcome::Failed;
    }
    if (!can_act) {
        return Outcome::NoEffect;
    }
    bool looked_at_all = seen_equal_again > 0;
    for (const Algorithm algorithm : kAlgorithms) {
        const bool is_seen = looked_at_runs.at(static_cast<std::size_t>(algorithm)) > 0;
        looked_at_all = looked_at_all && (is_seen || !touches.has(algorithm));
    }
    // A fix that never changed anything was not tested either.
    if (acted == 0 || differed == 0 || !looked_at_all) {
        return Outcome::NotTested;
    }
    return cured > 0 ? Outcome::Passed : Outcome::Harmless;
}

/// One run with one fix, and why a rule is broken in it.
struct Trials::Verdict {
    Comparison comparison;
    std::vector<std::string> listed = {};  // B numbers of the faults of the original that explain it. All on the list
    std::string partners = {};  // or: B numbers of the single fixes that end it. Not explained, but worth a look
    std::string reason = {};
};

namespace {

/// B numbers of the single fixes with which this fix breaks nothing more than the original does.
std::string partners_of(const Scenario& scenario, std::span<const Switch> together) {
    std::string names;
    if (compare_with(scenario, switches()).outcome() == Outcome::Failed) {
        return names;
    }
    for (const std::vector<Switch>& group : possible_partners(scenario, together)) {
        const Comparison both = compare_with(scenario, joined(together, group));
        if (both.new_violations.empty() && !both.side_effect && !both.not_equal_again) {
            names += (names.empty() ? "" : ", ") + std::string{group.front().bug};
        }
    }
    return names;
}

using HoldsWith = std::function<bool(Rule rule, std::string_view bug)>;

/// The faults on the list that only show with this fix on, and that broke one of these rules here: with their own fix
/// as well it holds. The original does not break the rule in this run, so it says nothing about them.
std::vector<std::string_view> shown_by(std::span<const Switch> together, const std::vector<Violation>& broken,
                                       const HoldsWith& holds_with) {
    std::vector<std::string_view> bugs;
    for (const ListedFault& one : listed_faults()) {
        const bool lets_it_show = std::ranges::find(together, one.with, &Switch::bug) != together.end();
        const bool is_broken = std::ranges::find(broken, one.rule, &Violation::rule) != broken.end();
        if (lets_it_show && is_broken && holds_with(one.rule, one.bug)) {
            bugs.push_back(one.bug);
        }
    }
    return bugs;
}

}  // namespace

Trials::Verdict Trials::judge(std::size_t run, std::span<const Switch> together, Against against) {
    const Scenario& scenario = list_[run].scenario;
    if (against == Against::AllFixes) {
        return {.comparison = compare(scenario, core_with(all_but(together)), core_with(Fixes{}),
                                      note_against_all(together), Rooms::Shared)};
    }
    Verdict verdict{.comparison = compare_with(scenario, together)};
    if (verdict.comparison.side_effect || verdict.comparison.broken().empty()) {
        return verdict;
    }
    if (!faults_[run]) {
        faults_[run] = faults_of_original(scenario);
    }
    const OriginalFaults& faults = *faults_[run];
    const Comparison& comparison = verdict.comparison;
    const HoldsWith holds_with = [&scenario, together](Rule rule, std::string_view bug) {
        const std::vector<Violation> broken =
            compare_with(scenario, joined(together, switches_named({std::string{bug}}))).broken();
        return std::ranges::find(broken, rule, &Violation::rule) == broken.end();
    };
    std::vector<Switch> all(together.begin(), together.end());
    std::vector<std::string> added;
    const auto add_fix = [&all, &added](std::span<const Switch> fix) {
        const std::vector<Switch> more = joined(all, fix);
        if (more.size() > all.size()) {
            added.emplace_back(fix.front().bug);
        }
        all = more;
    };
    std::ranges::for_each(faults.fixes, add_fix);
    for (const std::string_view bug : shown_by(together, comparison.new_violations, holds_with)) {
        add_fix(switches_named({std::string{bug}}));
    }
    const bool is_clean = !added.empty() && compare_with(scenario, all).outcome() != Outcome::Failed;
    Excuse excuse = excuse_for({.comparison = comparison,
                                .together = together,
                                .faults = faults,
                                .added = std::move(added),
                                .is_clean = is_clean,
                                .holds_with = holds_with});
    verdict.listed = std::move(excuse.bugs);
    verdict.reason = std::move(excuse.missing);
    if (verdict.listed.empty() && (!comparison.new_violations.empty() || comparison.not_equal_again)) {
        verdict.partners = partners_of(scenario, together);
    }
    return verdict;
}

FixResult Trials::try_fixes(std::span<const Switch> together, int jobs, Against against) {
    std::vector<Verdict> verdicts(list_.size());
    in_parallel(static_cast<int>(list_.size()), jobs, [this, &verdicts, together, against](int i) {
        const auto index = static_cast<std::size_t>(i);
        verdicts[index] = judge(index, together, against);
    });
    FixResult result;
    result.touches = note_for(together).touches;
    result.can_act = std::ranges::any_of(together, [](const Switch& one) { return one.when != never; });
    for (const Switch& one : together) {
        result.name += (result.name.empty() ? "" : " + ") + std::string{one.bug} + " " + std::string{one.name};
    }
    for (std::size_t i = 0; i < list_.size(); ++i) {
        const Verdict& verdict = verdicts[i];
        add(verdict.comparison, result);
        for (const std::string& bug : verdict.listed) {
            ++result.listed_faults[bug];
        }
        result.by_listed_faults += verdict.listed.empty() ? 0 : 1;
        if (verdict.comparison.outcome() != Outcome::Failed || !verdict.listed.empty()) {
            continue;
        }
        result.uncovered += verdict.partners.empty() ? 0 : 1;
        const std::string partners =
            verdict.partners.empty() ? ""
                                     : "nothing new with all fixes, and with one more of: " + verdict.partners + "\n";
        result.failures.push_back({.situation = list_[i],
                                   .violations = {},
                                   .last_minutes = partners + verdict.reason + text_of(verdict.comparison)});
    }
    return result;
}

FixResult try_fixes(std::span<const Switch> together, const std::vector<Situation>& list, int jobs, Against against) {
    return Trials{list}.try_fixes(together, jobs, against);
}

std::string_view label(Outcome outcome) {
    switch (outcome) {
        case Outcome::Passed:
            return "ok";
        case Outcome::Failed:
            return "FAILED";
        case Outcome::Uncovers:
            return "uncovers";
        case Outcome::NoEffect:
            return "no effect";
        case Outcome::Harmless:
            return "harmless";
        case Outcome::NotTested:
            break;
    }
    return "not tested";
}

namespace {

/// How long "equal again" was looked at with each algorithm that the fix touches.
std::string hours_of(const FixResult& result) {
    constexpr std::array<std::string_view, 4> kNames{"PID", "curve", "constant flow", "Hybrid"};
    if (!result.can_act) {
        return "; cannot act in this house, so any difference would be a failure";
    }
    std::ostringstream text;
    text << std::fixed << std::setprecision(0) << "; looked at";
    for (const Algorithm algorithm : kAlgorithms) {
        const auto index = static_cast<std::size_t>(algorithm);
        if (result.touches.has(algorithm) || result.looked_at_runs.at(index) > 0) {
            text << " " << kNames.at(index) << " " << result.looked_at_hours.at(index) << " h in "
                 << result.looked_at_runs.at(index) << (result.touches.has(algorithm) ? "" : " (not touched)") << ",";
        }
    }
    std::string line = text.str();
    line.pop_back();
    return line;
}

/// The listed faults that broke a rule although this fix was on.
std::string listed_of(const FixResult& result) {
    std::string names;
    for (const auto& [bug, runs] : result.listed_faults) {
        names += (names.empty() ? " (" : ", ") + bug + " " + std::to_string(runs);
    }
    return names.empty() ? names : names + ")";
}

}  // namespace

std::string text_of(const FixResult& result) {
    std::ostringstream text;
    const Outcome outcome = result.outcome();
    constexpr int kColumn = 12;
    text << std::left << std::setw(kColumn) << label(outcome) << result.name << ": " << result.runs
         << " runs, condition met in " << result.acted << ", looked at equal again in " << result.seen_equal_again
         << ", different in " << result.differed << ", cured " << result.cured << ", side effects "
         << result.side_effects << ", not equal again " << result.not_equal_again << ", newly broken rules "
         << result.new_violations << ", ended by one more fix " << result.uncovered
         << ", broken by listed faults of the original " << result.by_listed_faults << listed_of(result)
         << hours_of(result) << "\n";
    for (const Failure& failure : result.failures) {
        text << "  " << failure.situation.name << ": " << failure.last_minutes;
    }
    return text.str();
}

}  // namespace ot3::sim
