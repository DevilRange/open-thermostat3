#include "excuse.h"

#include <algorithm>
#include <optional>

namespace ot3::sim {

namespace {

bool contains(const std::vector<std::string>& bugs, std::string_view bug) {
    return std::ranges::find(bugs, bug) != bugs.end();
}

/// What the list says nothing about, although it broke a rule in this run and one of `added` ended it.
std::string not_listed(const BrokenRun& run) {
    std::string text;
    for (const OriginalFaults::Fault& fault : run.faults.faults) {
        if (contains(run.added, fault.bug) && !is_listed(fault.rule, fault.bug)) {
            text += "not on the list: " + std::string{name_of(fault.rule)} + " | " + fault.bug + "\n";
        }
    }
    return text;
}

/// The original does not break this rule, or at another moment. Only this fix lets the fault show, and that has a
/// place of its own on the list.
bool is_listed_with(const BrokenRun& run, Rule rule) {
    return std::ranges::any_of(run.together, [&run, rule](const Switch& one) {
        return std::ranges::any_of(run.added,
                                   [rule, &one](const std::string& bug) { return is_listed(rule, bug, one.bug); });
    });
}

/// The fault that lets both sides break this rule. `added` holds only as many fixes as it takes to end everything, and
/// one of them may end this by chance: a room that is not heated at all is not heated too little either. So if none of
/// them is on the list for this rule, one that is has to end it.
std::optional<std::string> cause_of(const BrokenRun& run, Rule rule) {
    const auto known = std::ranges::find_if(run.added, [rule](const std::string& bug) { return is_listed(rule, bug); });
    if (known != run.added.end()) {
        return *known;
    }
    for (const ListedFault& one : listed_faults()) {
        if (one.rule == rule && one.with.empty() && run.holds_with(rule, one.bug)) {
            return std::string{one.bug};
        }
    }
    return std::nullopt;
}

}  // namespace

Excuse excuse_for(const BrokenRun& run) {
    if (run.comparison.side_effect || run.comparison.not_equal_again) {
        return {};
    }
    if (run.added.empty() || !run.is_clean) {
        return {.bugs = {}, .missing = run.faults.problem};
    }
    Excuse excuse{.bugs = run.added, .missing = not_listed(run)};
    for (const Violation& violation : run.comparison.new_violations) {
        if (!is_listed_with(run, violation.rule)) {
            excuse.missing += "not on the list for this fix: " + std::string{name_of(violation.rule)} + "\n";
        }
    }
    for (const Violation& violation : run.comparison.kept_violations) {
        const std::optional<std::string> cause = cause_of(run, violation.rule);
        if (!cause) {
            excuse.missing +=
                "both break it, and no fault on the list does: " + std::string{name_of(violation.rule)} + "\n";
        } else if (!contains(excuse.bugs, *cause)) {
            excuse.bugs.push_back(*cause);
        }
    }
    if (!excuse.missing.empty()) {
        excuse.bugs.clear();
    }
    return excuse;
}

}  // namespace ot3::sim
