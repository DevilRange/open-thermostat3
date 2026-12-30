#pragma once

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "comparison.h"
#include "fix_conditions.h"
#include "fixes.h"
#include "scenario.h"

namespace ot3::sim {

/// How far the effect of a fix goes, in time and in what it touches.
struct Reach {
    EqualAgain equal_again;  ///< after the end of the condition
    MayDiffer may_differ;    ///< until then
    Touches touches;
};

/// One switch of the core with what it may change, and when.
struct Switch {
    std::string_view name;
    std::string_view bug;
    std::variant<bool Deviations::*, bool hybrid::HybridDeviations::*> on;
    Condition (*when)();
    Reach reach;
    std::array<std::string_view, 2> needs = {};  ///< B numbers of the fixes without which this one is wrong

    void set(Fixes& fixes, bool value) const;
    [[nodiscard]] bool is_on(const Fixes& fixes) const;
};

/// All switches of `Deviations` and then of `HybridDeviations`, in the same order.
[[nodiscard]] std::span<const Switch> switches();

/// Switches that make up one fix, together: those with the same B number. B06, for example, has two, and the first
/// alone would leave the house cold. What a fix needs is in its group, too. The last group holds all switches.
[[nodiscard]] std::vector<std::vector<Switch>> fix_groups();
/// Every pair of groups.
[[nodiscard]] std::vector<std::vector<Switch>> fix_pairs();

/// What to take out of all fixes to see what one of them does beside the others: its own switches and those that are
/// wrong without them. Not what it needs itself, because the condition of that would excuse a side effect of this one.
/// B139 and B72 or B73 need each other only in houses that are not in this simulation, so they are taken out one by
/// one.
[[nodiscard]] std::vector<Switch> to_take_out(std::span<const Switch> group);

/// These and all fixes that are wrong without them.
[[nodiscard]] std::vector<Switch> with_dependents(std::span<const Switch> together);

/// All fixes but these.
[[nodiscard]] Fixes all_but(std::span<const Switch> together);
/// By name or B number, with what they need. Empty if one of them does not exist.
[[nodiscard]] std::vector<Switch> switches_named(const std::vector<std::string>& names);

/// The note for these switches together: the comparison allows what any of them allows.
[[nodiscard]] FixNote note_for(std::span<const Switch> together);

/// The same for the comparison of all fixes but these with all fixes. The side with all fixes has to remember
/// everything right; the other one may do as the original where one of these is missing.
[[nodiscard]] FixNote note_against_all(std::span<const Switch> together);

/// What a thermostat with these fixes has to remember.
[[nodiscard]] MemoryFixes memory_of(const Fixes& fixes);

/// The core with these switches on and all others off.
[[nodiscard]] Fixes only_these(std::span<const Switch> together);

}  // namespace ot3::sim
