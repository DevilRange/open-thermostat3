// Decision 0006 for the Hybrid core: a fix may change something only under its condition
// (hybrid_conditions.h). Two houses get the same random disturbances, one with the original's behaviour, one with
// fixes. Until a condition has been true, both have to be the same in every bit.
//
// OT3_LONG_RUNS=n repeats everything with n times as many seeds and prints a table of the runs.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <span>
#include <string>

#include "hybrid_conditions.h"
#include "hybrid_fixes.h"
#include "hybrid_incidents.h"
#include "hybrid_world.h"

namespace ot3::test {
namespace {

using hybrid::State;
using Deviations = hybrid::HybridDeviations;

struct Fix {
    std::string name;
    HybridFix flag;
    bool FixConditions::* condition;
    /// The statistics show it, never the control.
    bool only_statistics = false;
    int hours = 6;  ///< of one run
};

const std::array<Fix, 22> kFixes = {{
    {"B70 hot water", &Deviations::hot_water_is_no_short_burn, &FixConditions::hot_water},
    {"B70 maximum", &Deviations::pause_has_a_maximum, &FixConditions::pause_is_long},
    {"B71 drop", &Deviations::window_needs_real_drop, &FixConditions::window_open},
    {"B71 sensor", &Deviations::window_waits_after_new_sensor, &FixConditions::sensor_changed},
    {"B72", &Deviations::trim_waits_without_request, &FixConditions::integral_moved_without_request},
    {"B73", &Deviations::rise_keeps_trim, &FixConditions::target_rose},
    {"B74", &Deviations::fallback_integral_holds, &FixConditions::fallback_was_held},
    {"B75 24 hours", &Deviations::statistics_cover_24_hours, &FixConditions::a_day_has_passed, true, 30},
    {"B75 burns", &Deviations::hot_water_does_not_split_burns, &FixConditions::burn_was_interrupted, true},
    {"B76", &Deviations::end_times_are_cleared, &FixConditions::ended_for_weeks},
    {"B77a", &Deviations::reset_forgets_everything, &FixConditions::was_reset},
    {"B77b", &Deviations::restore_sets_hours, &FixConditions::curve_was_edited},
    {"B77c", &Deviations::burn_hold_needs_flame, &FixConditions::burn_hold_without_flame},
    {"B77f", &Deviations::new_limit_waits, &FixConditions::limit_changed_while_held},
    {"B139", &Deviations::reach_assist_is_temporary, &FixConditions::assist_ran},
    {"B186", &Deviations::limit_needs_outside, &FixConditions::outside_was_lost, false, 12},
    {"B187", &Deviations::lost_outside_stays_lost, &FixConditions::outside_was_lost},
    {"F01 learning", &Deviations::learning_waits_after_new_sensor, &FixConditions::sensor_changed},
    {"B185", &Deviations::learned_values_follow_settings, &FixConditions::learned_value_was_changed},
    {"B107", &Deviations::calibration_needs_heating_flame, &FixConditions::calibration_saw_other_flame},
    {"B108", &Deviations::impossible_modulation_is_unknown, &FixConditions::impossible_modulation},
    {"B109", &Deviations::low_power_respects_cap, &FixConditions::low_power_above_cap},
}};

/// The end times come back after 24.9 days: hybrid_fixes_governor_test.cpp. The outside value counts again after 49.7:
/// hybrid_lost_outside_test.cpp. The settings with the learned values are not in this comparison:
/// hybrid_learned_changes_test.cpp.
bool happens_within_hours(const Fix& fix) {
    return fix.flag != &Deviations::end_times_are_cleared && fix.flag != &Deviations::lost_outside_stays_lost &&
           fix.flag != &Deviations::learned_values_follow_settings;
}

/// Rules for every pass, whatever is switched on (decision 0006, no. 4). Returns the broken one.
class Rules {
public:
    std::string check(const World& world, const Deviations& fixes, const Actions& actions) {
        if (fixes.reach_assist_is_temporary && learns_too_fast(world, actions.reset || actions.curve_edited)) {
            return "learned flow changed by more than 1 K a day";
        }
        const hybrid::Decision& decision = world.algorithm.result().decision;
        const hybrid::Inputs& in = world.inputs;
        if (!(world.flow_c >= hybrid::kFlowOffC && world.flow_c <= world.settings.ch_max_c)) {
            return "setpoint out of range";
        }
        if (world.other_algorithm || world.low_power.calibrating()) {
            cold_s_ = 0;
            pause_s_ = 0;
            return "";
        }
        const bool heats = world.flow_c > hybrid::kFlowOffC;
        if (heats && !in.heating_enabled && decision.state != State::Frost) {
            return "heats while switched off";
        }
        const float cap = world.settings.emitter_cap_c;
        const bool respects_cap =
            fixes.low_power_respects_cap && cap > hybrid::kFlowOffC && decision.state != State::Frost;
        // After a lower cap and after frost protection, which does not respect it (design decision 77), the setpoint
        // comes down over some minutes, as in the original. It has to fall in every pass.
        if (heats && respects_cap && world.flow_c > cap && world.flow_c >= last_flow_c_) {
            return "above the cap";
        }
        last_flow_c_ = world.flow_c;
        pause_s_ = decision.state == State::OffLock ? pause_s_ + 1 : 0;
        if (fixes.pause_has_a_maximum && pause_s_ > 3 * world.settings.min_off_s) {
            return "pause without end";
        }
        const bool is_cold = in.heating_enabled && in.target_c - in.room_c > 1.0F &&
                             !world.algorithm.result().window_open && (cap == 0.0F || cap > 25.0F);
        cold_s_ = is_cold && !heats ? cold_s_ + 1 : 0;
        const bool pause_can_end = fixes.pause_has_a_maximum;
        if (pause_can_end && cold_s_ > 3600) {
            const hybrid::Result& result = world.algorithm.result();
            return "no heat in a cold room, state " + std::to_string(static_cast<int>(decision.state)) + ", curve " +
                   std::to_string(result.curve_c) + ", trim " + std::to_string(result.trim_k) + ", target " +
                   std::to_string(in.target_c) + ", room " + std::to_string(in.room_c) + ", outside " +
                   std::to_string(in.outside_c);
        }
        return "";
    }

private:
    /// The limits of the learned flow act at once: after a new `emitterCap` the nightly step may go there in one step.
    static bool is_a_limit(float flow_c, const hybrid::Settings& settings) {
        if (settings.appliance == Appliance::HeatPump) {
            return flow_c == 30.0F || flow_c == 60.0F;
        }
        const float cap = settings.emitter_cap_c;
        return cap > 0.0F ? flow_c == 28.0F || flow_c == cap : flow_c == 35.0F || flow_c == 85.0F;
    }

    /// Only the nightly step may change the learned flow, unless the user does.
    bool learns_too_fast(const World& world, bool changed_by_user) {
        constexpr std::uint32_t kAlmostADayMs = 72'000'000;
        const float learned = world.algorithm.learned().design_flow_c;
        const float now = hybrid::known(learned) ? learned : world.settings.flow_at_design_c;
        const bool changes = !changed_by_user && now != learned_flow_c_ && learned_flow_c_ > 0.0F;
        const bool too_soon = has_learned_ && world.inputs.now_ms - learned_ms_ < kAlmostADayMs;
        const bool large = std::fabs(now - learned_flow_c_) > 1.0F && !is_a_limit(now, world.settings);
        const bool too_fast = changes && (too_soon || large);
        if (changes) {
            has_learned_ = true;
            learned_ms_ = world.inputs.now_ms;
        }
        learned_flow_c_ = now;
        return too_fast;
    }

    float learned_flow_c_ = 0.0F;
    bool has_learned_ = false;
    std::uint32_t learned_ms_ = 0;
    int cold_s_ = 0;
    int pause_s_ = 0;
    float last_flow_c_ = 0.0F;
};

/// A day of the same weather, in a room that stays 1.4 K too cold: whatever the integrals and the learned curve were
/// before, both end at their limits. The boiler burns for 20 minutes and pauses for 10. It does not allow pulsing,
/// because whether the original pulses depends on what was before, and the phases never meet again. The water is cold,
/// so that the original does not get stuck in the pause after a short burn (H1, without the fix for B70). There is no
/// `emitterCap`, because a learned flow above it stays where it is.
void settle(World& world) {
    constexpr int kSeconds = 24 * 3600 + 1100;
    constexpr float kTargetC = 20.0F;
    world.conditions = {};
    world.other_algorithm = false;
    world.zero_while_pulsing = false;
    world.settings.emitter_cap_c = 0.0F;
    world.settings.emitter_base_c = hybrid::emitter_base(0.0F);
    world.algorithm.apply(world.settings);
    world.inputs.heating_enabled = true;
    world.inputs.target_c = kTargetC;
    world.inputs.outside_c = -5.0F;
    hybrid::BoilerReadings readings{};
    readings.flow_c = 25.0F;
    readings.return_c = 22.0F;
    readings.return_usable = true;
    readings.pump_control_off = true;
    readings.modulation_percent = 50;
    for (int second = 0; second < kSeconds; ++second) {
        readings.flame = second % 1800 < 1200;
        readings.ch_active = readings.flame;
        world.pass_with(readings, kTargetC - 1.4F);
    }
}

/// After the condition is over, the runs meet again: no fix leaves a lasting difference in what the boiler gets.
std::string difference_after_settling(World& original, World& fixed) {
    constexpr float kSameK = 0.05F;
    settle(original);
    settle(fixed);
    const State state = fixed.algorithm.result().decision.state;
    const float curve_k = fixed.algorithm.result().curve_c - original.algorithm.result().curve_c;
    const bool same_state = state == original.algorithm.result().decision.state;
    if (same_state && std::fabs(fixed.flow_c - original.flow_c) <= kSameK && std::fabs(curve_k) <= kSameK) {
        return "";
    }
    return "curve " + std::to_string(curve_k) + " K higher, state " + std::to_string(static_cast<int>(state)) +
           ", setpoint " + std::to_string(fixed.flow_c) + " instead of " + std::to_string(original.flow_c) +
           " after settling";
}

struct Outcome {
    int equal_s = 0;  ///< how long the runs were the same and had to be
    bool condition_was_true = false;
    bool differed = false;
    std::string failure;  ///< empty = none
};

Outcome run_twins(std::uint32_t seed, std::span<const Fix> fixes, int seconds, bool settles) {
    Deviations deviations = kHybridOriginal;
    for (const Fix& fix : fixes) {
        deviations.*fix.flag = true;
    }
    const Plan plan(seed, seconds);
    World original = plan.world(kHybridOriginal);
    World fixed = plan.world(deviations);
    FixConditions conditions;
    Rules rules;
    Outcome outcome;
    const auto fails = [&](const std::string& reason, int second) {
        outcome.failure = reason + " in second " + std::to_string(second) + ", seed " + std::to_string(seed);
        return outcome;
    };
    std::size_t next = 0;
    for (int second = 1; second <= seconds; ++second) {
        Actions actions;
        for (; next < plan.incidents.size() && plan.incidents[next].second == second; ++next) {
            Actions same;
            plan.incidents[next].happen(original, actions);
            plan.incidents[next].happen(fixed, same);
        }
        conditions.look_before(original, actions);
        plan.set_clock(original, second);
        plan.set_clock(fixed, second);
        original.pass();
        fixed.pass();
        conditions.look_after(original);
        if (const std::string broken = rules.check(fixed, deviations, actions); !broken.empty()) {
            return fails(broken, second);
        }
        const bool control_is_same = original.control_values() == fixed.control_values();
        const bool all_is_same = control_is_same && original.statistics_values() == fixed.statistics_values();
        outcome.differed |= !all_is_same;
        for (const Fix& fix : fixes) {
            outcome.condition_was_true |= conditions.*fix.condition;
        }
        if (!outcome.condition_was_true) {
            outcome.equal_s = second;
            if (!all_is_same) {
                return fails("difference without the condition", second);
            }
        }
        const bool only_statistics = std::ranges::all_of(fixes, &Fix::only_statistics);
        if (only_statistics && !control_is_same) {
            return fails("the control has changed", second);
        }
    }
    if (settles) {
        if (const std::string difference = difference_after_settling(original, fixed); !difference.empty()) {
            return fails(difference, seconds);
        }
    }
    return outcome;
}

std::uint32_t long_runs() {
    const char* const text = std::getenv("OT3_LONG_RUNS");
    return text == nullptr ? 0 : static_cast<std::uint32_t>(std::atoi(text));
}

TEST_CASE("side effects: every fix is in the table") {
    CHECK(sizeof(Deviations) == kFixes.size());
    for (const Fix& fix : kFixes) {
        CHECK_FALSE(kHybridOriginal.*fix.flag);
        CHECK(Deviations{}.*fix.flag);
    }
}

TEST_CASE("side effects: each fix alone changes something only under its condition") {
    constexpr std::uint32_t kEnoughForEveryFix = 20;
    const std::uint32_t seeds = 6 * std::max(1U, long_runs());
    std::uint32_t seed = 1;
    for (const Fix& fix : kFixes) {
        CAPTURE(fix.name);
        double equal_h = 0.0;
        std::uint32_t with_condition = 0;
        std::uint32_t different = 0;
        for (std::uint32_t i = 0; i < seeds; ++i) {
            const Outcome outcome = run_twins(seed++, {&fix, 1}, fix.hours * 3600, true);
            CHECK(outcome.failure == "");
            equal_h += outcome.equal_s / 3600.0;
            with_condition += outcome.condition_was_true ? 1U : 0U;
            different += outcome.differed ? 1U : 0U;
        }
        if (long_runs() > 0) {
            std::cout << std::left << std::setw(16) << fix.name << std::right << std::fixed << std::setprecision(0)
                      << std::setw(8) << equal_h << " h equal before the condition, true in " << std::setw(5)
                      << with_condition << " of " << seeds << " runs, different in " << different << '\n';
            if (long_runs() >= kEnoughForEveryFix) {
                CHECK((different > 0) == happens_within_hours(fix));
            }
        }
    }
}

TEST_CASE("side effects: every pair, and all together") {
    constexpr int kSeconds = 2 * 3600;
    std::uint32_t seed = 100'000;
    for (std::uint32_t round = 0; round < std::max(1U, long_runs()); ++round) {
        for (std::size_t i = 0; i < kFixes.size(); ++i) {
            for (std::size_t j = i + 1; j < kFixes.size(); ++j) {
                const std::array<Fix, 2> pair{kFixes[i], kFixes[j]};
                CAPTURE(pair[0].name);
                CAPTURE(pair[1].name);
                CHECK(run_twins(seed++, pair, kSeconds, long_runs() > 0).failure == "");
            }
        }
        for (int i = 0; i < 6; ++i) {
            CHECK(run_twins(seed++, kFixes, 6 * 3600, true).failure == "");
        }
    }
}

}  // namespace
}  // namespace ot3::test
