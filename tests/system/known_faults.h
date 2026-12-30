#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "comparison.h"
#include "fix_notes.h"
#include "situations.h"

/// With one fix on, all other faults of the original are still there, on purpose. A rule that is broken because of them
/// is no fault of this fix. That has to be proved for each run, and the fault has to be on the list.
namespace ot3::sim {

/// This rule is broken as long as the fix with this number is off.
struct ListedFault {
    Rule rule = Rule::MessagesFlow;
    std::string_view bug;
    std::string_view source;  ///< the sentence of the specification that says what the original does
    /// Empty: the original breaks the rule at the same moment. Otherwise only with this other fix on: it lets the fault
    /// show at a moment at which another fault hides it in the original.
    std::string_view with = {};
};
[[nodiscard]] std::span<const ListedFault> listed_faults();
[[nodiscard]] bool is_listed(Rule rule, std::string_view bug, std::string_view with = {});

/// Which faults of the original break rules in one run.
struct OriginalFaults {
    struct Fault {
        Rule rule = Rule::MessagesFlow;
        std::string bug;
        std::string example;
    };
    /// As few as possible: without any one of them a rule is broken. With all of them none is.
    std::vector<std::vector<Switch>> fixes;
    std::vector<Fault> faults;
    std::string problem;  ///< also broken with all fixes on. Then nothing is explained
};
[[nodiscard]] OriginalFaults faults_of_original(const Scenario& scenario);

/// The original against the core with these switches on.
[[nodiscard]] Comparison compare_with(const Scenario& scenario, std::span<const Switch> together);

/// `together` and `more`, each switch once.
[[nodiscard]] std::vector<Switch> joined(std::span<const Switch> together, std::span<const Switch> more);

/// All fixes of one B number, without those that are already on and those that never act in this run.
[[nodiscard]] std::vector<std::vector<Switch>> possible_partners(const Scenario& scenario,
                                                                 std::span<const Switch> together);

/// For every rule that the original breaks in these runs: because of which fault, how often, with one example.
struct FaultTable {
    std::string text;
    bool all_listed = true;
};
[[nodiscard]] FaultTable fault_table(const std::vector<Situation>& list, int jobs);

}  // namespace ot3::sim
