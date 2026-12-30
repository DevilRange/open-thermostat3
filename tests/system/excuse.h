#pragma once

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "comparison.h"
#include "fix_notes.h"
#include "known_faults.h"

namespace ot3::sim {

/// A run in which a rule is broken with one fix on, and what was found out about it.
struct BrokenRun {
    const Comparison& comparison;
    std::span<const Switch> together;  ///< the fix
    const OriginalFaults& faults;      ///< of the original in the same run
    std::vector<std::string> added;    ///< B numbers of the fixes for these faults, without those in `together`
    bool is_clean = false;             ///< with these fixes on as well the run breaks no rule and is equal again
    /// With `together` and the fix with this number the rule holds. Asked only about faults that are on the list.
    std::function<bool(Rule rule, std::string_view bug)> holds_with;
};

/// Whether other faults of the original explain every broken rule of a run, each proven in this run and on the list
/// (known_faults.h). Decision 0006: a rule that the fixed side breaks is a failure, whatever the original does.
struct Excuse {
    std::vector<std::string> bugs;  ///< which ones; empty: no excuse
    std::string missing;            ///< why not
};
[[nodiscard]] Excuse excuse_for(const BrokenRun& run);

}  // namespace ot3::sim
