#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "campaign.h"
#include "fix_notes.h"
#include "known_faults.h"
#include "situations.h"

namespace ot3::sim {

/// What came out of comparing the original with some fixes switched on, over many runs (decision 0006, points 2 to 4).
struct FixResult {
    std::string name;
    int runs = 0;
    int acted = 0;             ///< the condition of a fix was true at least once
    int seen_equal_again = 0;  ///< and the run was long enough to look at "equal again"
    int differed = 0;          ///< and the two runs were not the same
    int side_effects = 0;
    int not_equal_again = 0;
    int new_violations = 0;
    /// Of these, the ones that need another fix: with all fixes on the rule holds, and one more fix is enough. Then
    /// this fix only lets a known fault show that was hidden before, as a sensor that wrongly counts as failed hides
    /// what the curve does. Never "ok": someone has to look whether the named fix is the right explanation.
    int uncovered = 0;
    /// Runs in which the fixed side breaks a rule only because of other faults of the original, all of them listed. The
    /// same fix together with the fixes for these is clean in the same run.
    int by_listed_faults = 0;
    std::map<std::string, int> listed_faults;  ///< B number and how many of these runs
    /// Runs in which the original broke a rule and the fixed side did not: what a test without the fix would show.
    int cured = 0;
    bool can_act = true;  ///< false if the condition of every switch is `never`
    Touches touches;
    std::array<int, 4> looked_at_runs{};  ///< for each algorithm, see Comparison::looked_at_ms
    std::array<double, 4> looked_at_hours{};
    std::vector<Failure> failures;

    /// Passed only if the fix has changed something, and if "equal again" was looked at with every algorithm that it
    /// touches.
    [[nodiscard]] Outcome outcome() const;
};

enum class Against : std::uint8_t {
    Original,  ///< the original against the original with these fixes
    AllFixes,  ///< all fixes but these against all fixes: what we build, and whatever these do to the others
};

/// Both sides feel the room of the side without the fixes, so that only differences in the controller count.
[[nodiscard]] FixResult try_fixes(std::span<const Switch> together, const std::vector<Situation>& list, int jobs,
                                  Against against = Against::Original);
/// The same for many fixes with the same runs: what the original does wrong in each run is found out only once.
class Trials {
public:
    explicit Trials(const std::vector<Situation>& list) : list_(list), faults_(list.size()) {}
    [[nodiscard]] FixResult try_fixes(std::span<const Switch> together, int jobs, Against against);

private:
    struct Verdict;
    [[nodiscard]] Verdict judge(std::size_t run, std::span<const Switch> together, Against against);

    const std::vector<Situation>& list_;
    std::vector<std::optional<OriginalFaults>> faults_;
};

/// The runs in which the conditions of all these fixes are met at least once. Two fixes can disturb each other only
/// there, so pairs need no others.
[[nodiscard]] std::vector<Situation> runs_that_concern(std::span<const Switch> together,
                                                       const std::vector<Situation>& list,
                                                       const std::vector<std::vector<bool>>& met);

/// For each run, which conditions are met in it, in the order of switches(): with the original or with all fixes on.
/// Some come true only after another fix: the original never notices that the wired sensor has failed (B04), so B02
/// would seem to have nothing to do.
[[nodiscard]] std::vector<std::vector<bool>> conditions_met(const std::vector<Situation>& list, int jobs);

[[nodiscard]] std::string_view label(Outcome outcome);
[[nodiscard]] std::string text_of(const FixResult& result);

}  // namespace ot3::sim
