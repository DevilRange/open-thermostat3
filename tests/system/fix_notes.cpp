#include "fix_notes.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

namespace ot3::sim {

namespace {

// Every aspect has a time: only the integral and what Hybrid remembers may stay different.
/// The room filter has followed. The band has been crossed once more: until then heating may stay on in one run and off
/// in the other.
constexpr std::int64_t kFilterMs = 30 * kMinuteMs;
constexpr std::int64_t kBandMs = 2 * kHourMs;
/// The slow IDs come one turn earlier or later from then on, and each has been sent once more.
constexpr EqualAgain kSlowTurn{
    .room_ms = 10 * kSecondMs, .output_ms = 5 * kMinuteMs, .line_ms = 15 * kMinuteMs, .integral_ms = 5 * kMinuteMs};
/// PID or Hybrid has run with other values, or in one run only, so the integral or what Hybrid learned stays different.
constexpr EqualAgain kMemoryStays{.room_ms = kFilterMs,
                                  .output_ms = kBandMs,
                                  .line_ms = kBandMs,
                                  .integral_ms = std::nullopt,
                                  .hybrid_stays_different = true};
/// Only Hybrid has learned something else: from another outside temperature, or from other water in the boiler.
constexpr EqualAgain kHybridLearned{.room_ms = 10 * kSecondMs,
                                    .output_ms = kBandMs,
                                    .line_ms = kBandMs,
                                    .integral_ms = 10 * kSecondMs,
                                    .hybrid_stays_different = true};
/// The same, but the next pass gives the same output again.
constexpr EqualAgain kHybridLearnedAtOnce{.room_ms = 10 * kSecondMs,
                                          .output_ms = 10 * kSecondMs,
                                          .line_ms = 3 * kMinuteMs,
                                          .integral_ms = 10 * kSecondMs,
                                          .hybrid_stays_different = true};

constexpr Touches kEveryAlgorithm{.pid = true, .curve = true, .constant_flow = true, .hybrid = true};
constexpr Touches kWithOutside{.pid = false, .curve = true, .constant_flow = false, .hybrid = true};
constexpr Touches kWithMemory{.pid = true, .curve = false, .constant_flow = false, .hybrid = true};
constexpr Touches kOnlyHybrid{.pid = false, .curve = false, .constant_flow = false, .hybrid = true};
constexpr Touches kNotHybrid{.pid = true, .curve = true, .constant_flow = true, .hybrid = false};
constexpr Touches kNoAlgorithm{};

constexpr Reach kNothing{};  // only with the condition `never`
constexpr Reach kEverything{.equal_again = kMemoryStays,
                            .may_differ = {.room = true, .output = true, .integral = true, .flags = true, .line = true},
                            .touches = kEveryAlgorithm};
/// The room temperature, and all that follows from it.
constexpr Reach kRoom{.equal_again = kMemoryStays,
                      .may_differ = {.room = true, .output = true, .integral = true, .flags = false, .line = true},
                      .touches = kEveryAlgorithm};
constexpr Reach kOutside{
    .equal_again = kHybridLearned,
    .may_differ = {.room = false, .output = true, .integral = false, .flags = false, .line = false},
    .touches = kWithOutside};
constexpr Reach kLimits{.equal_again = kMemoryStays,
                        .may_differ = {.room = false, .output = true, .integral = true, .flags = false, .line = true},
                        .touches = kEveryAlgorithm};
constexpr Reach kStoredIntegral{
    .equal_again = kMemoryStays,
    .may_differ = {.room = false, .output = true, .integral = true, .flags = false, .line = false},
    .touches = kWithMemory};
/// Hybrid's call for heat goes on after another algorithm was chosen.
constexpr Reach kHybridCall{
    .equal_again = kHybridLearnedAtOnce,
    .may_differ = {.room = false, .output = true, .integral = false, .flags = false, .line = false},
    .touches = kNotHybrid};
/// Heating or not, while the control has nothing to decide.
constexpr Reach kIdleOutput{
    .equal_again = kHybridLearnedAtOnce,
    .may_differ = {.room = false, .output = true, .integral = false, .flags = false, .line = false},
    .touches = kEveryAlgorithm};
constexpr Reach kHotWater{
    .equal_again = kSlowTurn,
    .may_differ = {.room = false, .output = false, .integral = false, .flags = true, .line = true},
    .touches = kNoAlgorithm};
constexpr Reach kOnlyWords{
    .equal_again = kSlowTurn,
    .may_differ = {.room = false, .output = false, .integral = false, .flags = false, .line = true},
    .touches = kNoAlgorithm};
/// The boiler may burn otherwise, and Hybrid learns from its water.
constexpr Reach kModulation{
    .equal_again = kHybridLearnedAtOnce,
    .may_differ = {.room = false, .output = true, .integral = false, .flags = false, .line = true},
    .touches = kOnlyHybrid};
constexpr Reach kHybrid{.equal_again = kHybridLearned,
                        .may_differ = {.room = false, .output = true, .integral = false, .flags = false, .line = false},
                        .touches = kOnlyHybrid};

/// What two notes allow together. No aspect is ever left out.
EqualAgain later_of(const EqualAgain& left, const EqualAgain& right) {
    EqualAgain later{.room_ms = std::max(left.room_ms, right.room_ms),
                     .output_ms = std::max(left.output_ms, right.output_ms),
                     .line_ms = std::max(left.line_ms, right.line_ms),
                     .integral_ms = std::nullopt,
                     .hybrid_stays_different = left.hybrid_stays_different || right.hybrid_stays_different};
    if (left.integral_ms && right.integral_ms) {
        later.integral_ms = std::max(*left.integral_ms, *right.integral_ms);
    }
    return later;
}

using D = Deviations;
using H = hybrid::HybridDeviations;

constexpr std::array<Switch, sizeof(Deviations) + sizeof(H)> kSwitches{{
    {"builtin_needs_reading", "B03", &D::builtin_needs_reading, builtin_without_reading, kRoom, {"B13"}},
    {"silent_sensor_fails", "B04", &D::silent_sensor_fails, wired_sensor_silent, kRoom, {"B02", "B05"}},
    {"builtin_poll_by_elapsed_time", "B05", &D::builtin_poll_by_elapsed_time, builtin_after_wrap, kRoom},
    {"power_on_value_dropped", "B63", &D::power_on_value_dropped, external_reports_85, kRoom, {"B13"}},
    {"fault_settings_work", "B48", &D::fault_settings_work, external_jumps, kRoom},
    {"pushed_range_checked", "H12", &D::pushed_range_checked, pushed_out_of_range, kRoom, {"B13"}},
    {"pushed_jump_in_kelvin", "B62", &D::pushed_jump_in_kelvin, pushed_jumps, kRoom},
    {"pushed_lasts_longer", "B47", &D::pushed_lasts_longer, pushed_older_than_2_minutes, kRoom},
    {"pushed_failure_latched", "B64", &D::pushed_failure_latched, pushed_failure_ends, kRoom},
    {"kept_values_only_at_start", "B184", &D::kept_values_only_at_start, never, kNothing},
    {"filter_recovers", "H12", &D::filter_recovers, pushed_breaks_filter, kRoom},
    {"filter_factor_checked", "B85", &D::filter_factor_checked, filter_factor_unusable, kRoom},
    {"builtin_always_read", "F04", &D::builtin_always_read, builtin_just_chosen, kRoom},
    {"outside_expires", "B06", &D::outside_expires, outside_missing, kOutside},
    {"boiler_zero_is_a_value", "B11", &D::boiler_zero_is_a_value, boiler_outside_zero, kOutside, {"B80", ""}},
    {"outside_loss_bridged", "B06", &D::outside_loss_bridged, outside_missing, kOutside},
    {"lost_boiler_value_bridged", "no. 1", &D::lost_boiler_value_bridged, boiler_value_lost, kOutside, {"B06", "B10"}},
    {"boiler_instead_of_vendor_weather",
     "no. 65",
     &D::boiler_instead_of_vendor_weather,
     vendor_weather_chosen,
     kOutside,
     {"B06"}},
    {"weather_needs_key_and_position", "B181", &D::weather_needs_key_and_position, never, kNothing},
    {"weather_asked_at_any_uptime", "B182", &D::weather_asked_at_any_uptime, never, kNothing},
    {"off_ignores_sensor_failure", "B02", &D::off_ignores_sensor_failure, off_with_failed_sensor, kIdleOutput},
    {"works_without_room_value", "B13", &D::works_without_room_value, no_room_value_yet, kLimits, {"B02", "B47"}},
    {"idle_is_off", "K05", &D::idle_is_off, idle_with_ch_min, kIdleOutput},
    {"ch_max_10_is_none", "B17", &D::ch_max_10_is_none, ch_max_is_10, kLimits},
    {"bounds_follow_settings", "B16", &D::bounds_follow_settings, limits_changed, kLimits},
    {"band_off_without_number", "H12", &D::band_off_without_number, pushed_breaks_filter, kRoom},
    {"hybrid_call_each_pass", "B19", &D::hybrid_call_each_pass, hybrid_call_left_over, kHybridCall},
    {"boost_ends_for_good", "B07", &D::boost_ends_for_good, boost_ended_24_days_ago, kHotWater},
    {"boost_never_lowers", "B82", &D::boost_never_lowers, boost_below_setpoint, kHotWater},
    {"legionella_day_fits", "B08", &D::legionella_day_fits, legionella_after_day_127, kHotWater},
    {"legionella_waits_for_boiler", "B147", &D::legionella_waits_for_boiler, legionella_without_boiler, kHotWater},
    {"dhw_setpoint_within_range", "B146", &D::dhw_setpoint_within_range, hot_water_out_of_range, kHotWater},
    {"selected_algorithm_takes_integral", "B14", &D::selected_algorithm_takes_integral, small_integral_restored,
     kStoredIntegral},
    {"stored_integral_stays_usable", "B78", &D::stored_integral_stays_usable, stored_integral_doubtful,
     kStoredIntegral},
    {"integral_saving_latched", "B15", &D::integral_saving_latched, restart_after_24_days, kStoredIntegral},
    {"only_finite_integral_saved", "B78", &D::only_finite_integral_saved, never, kNothing},
    {"integral_kept_without_network", "B155", &D::integral_kept_without_network, integral_without_network,
     kStoredIntegral},
    {"wrap_safe_timers", "B01", &D::wrap_safe_timers, counter_wraps, kEverything},
    {"lost_until_answered", "B83", &D::lost_until_answered, never, kNothing},
    {"no_quarantine_for_steady_values", "B10", &D::no_quarantine_for_steady_values, boiler_outside_steady, kOutside},
    {"invalid_data_is_no_value", "B80", &D::invalid_data_is_no_value, never, kNothing},
    {"no_dhw_setpoint_while_off", "B18", &D::no_dhw_setpoint_while_off, hot_water_off, kOnlyWords},
    {"restore_ch_limit", "B79", &D::restore_ch_limit, written_limit_removed, kLimits},
    {"modulation_limit_counts_if_heard", "B145", &D::modulation_limit_counts_if_heard, words_not_answered, kModulation},
    {"impossible_modulation_proves_nothing", "B108", &D::impossible_modulation_proves_nothing, never, kNothing},
    {"full_log_words", "B81", &D::full_log_words, never, kNothing},

    {"hot_water_is_no_short_burn", "B70", &H::hot_water_is_no_short_burn, hot_water_in_hybrid, kHybrid, {"B77c"}},
    {"pause_has_a_maximum", "B70", &H::pause_has_a_maximum, hybrid_waits_long, kHybrid, {"B77c"}},
    {"burn_hold_needs_flame", "B77c", &H::burn_hold_needs_flame, burn_held_without_flame, kHybrid},
    {"trim_waits_without_request", "B72", &H::trim_waits_without_request, hybrid_requests_nothing, kHybrid, {"B139"}},
    {"rise_keeps_trim", "B73", &H::rise_keeps_trim, target_rises_in_hybrid, kHybrid, {"B139"}},
    {"fallback_integral_holds", "B74", &H::fallback_integral_holds, hybrid_on_fallback, kHybrid},
    {"window_needs_real_drop", "B71", &H::window_needs_real_drop, hybrid_sees_window, kHybrid},
    {"window_waits_after_new_sensor", "B71", &H::window_waits_after_new_sensor, hybrid_sees_window, kHybrid},
    {"limit_needs_outside", "B186", &H::limit_needs_outside, hybrid_on_fallback, kHybrid},
    {"lost_outside_stays_lost", "B187", &H::lost_outside_stays_lost, never, kNothing},
    {"end_times_are_cleared", "B76", &H::end_times_are_cleared, never, kNothing},
    {"statistics_cover_24_hours", "B75", &H::statistics_cover_24_hours, never, kNothing},
    {"hot_water_does_not_split_burns", "B75", &H::hot_water_does_not_split_burns, never, kNothing},
    {"reach_assist_is_temporary", "B139", &H::reach_assist_is_temporary, reach_assist_runs, kHybrid, {"B72", "B73"}},
    {"learned_values_follow_settings", "B185", &H::learned_values_follow_settings, never, kNothing},
    {"learning_waits_after_new_sensor", "F01", &H::learning_waits_after_new_sensor, never, kNothing},
    {"reset_forgets_everything", "B77a", &H::reset_forgets_everything, never, kNothing},
    {"restore_sets_hours", "B77b", &H::restore_sets_hours, never, kNothing},
    {"new_limit_waits", "B77f", &H::new_limit_waits, never, kNothing},
    {"calibration_needs_heating_flame", "B107", &H::calibration_needs_heating_flame, never, kNothing},
    {"impossible_modulation_is_unknown", "B108", &H::impossible_modulation_is_unknown, never, kNothing},
    {"low_power_respects_cap", "B109", &H::low_power_respects_cap, never, kNothing},
}};

MayDiffer either(const MayDiffer& left, const MayDiffer& right) {
    return {.room = left.room || right.room,
            .output = left.output || right.output,
            .integral = left.integral || right.integral,
            .flags = left.flags || right.flags,
            .line = left.line || right.line};
}

Touches either(const Touches& left, const Touches& right) {
    return {.pid = left.pid || right.pid,
            .curve = left.curve || right.curve,
            .constant_flow = left.constant_flow || right.constant_flow,
            .hybrid = left.hybrid || right.hybrid};
}

/// Each one is asked in every tick, because they remember something.
Condition any_of(std::vector<Condition> conditions) {
    return [conditions = std::move(conditions)](const Truth& truth, const ThermostatState& state) mutable {
        bool any = false;
        for (Condition& condition : conditions) {
            any = condition(truth, state) || any;
        }
        return any;
    };
}

/// Adds what they need, and what that needs.
void complete(std::vector<Switch>& together) {
    for (std::size_t i = 0; i < together.size(); ++i) {
        const auto needs = together[i].needs;
        for (const Switch& one : kSwitches) {
            const bool is_needed = std::ranges::find(needs, one.bug) != needs.end();
            if (is_needed && std::ranges::find(together, one.name, &Switch::name) == together.end()) {
                together.push_back(one);
            }
        }
    }
}

}  // namespace

void Switch::set(Fixes& fixes, bool value) const {
    if (const auto* const of_core = std::get_if<bool Deviations::*>(&on)) {
        fixes.core.** of_core = value;
    } else {
        fixes.hybrid.*std::get<bool H::*>(on) = value;
    }
}

bool Switch::is_on(const Fixes& fixes) const {
    const auto* const of_core = std::get_if<bool Deviations::*>(&on);
    return of_core != nullptr ? fixes.core.**of_core : fixes.hybrid.*std::get<bool H::*>(on);
}

std::span<const Switch> switches() {
    return kSwitches;
}

std::vector<std::vector<Switch>> fix_groups() {
    std::vector<std::vector<Switch>> groups;
    for (const Switch& one : kSwitches) {
        const auto same = std::ranges::find_if(
            groups, [&one](const std::vector<Switch>& group) { return group.front().bug == one.bug; });
        if (same == groups.end()) {
            groups.push_back({one});
        } else {
            same->push_back(one);
        }
    }
    std::ranges::for_each(groups, complete);
    groups.emplace_back(kSwitches.begin(), kSwitches.end());
    return groups;
}

std::vector<std::vector<Switch>> fix_pairs() {
    std::vector<std::vector<Switch>> groups = fix_groups();
    groups.pop_back();  // all together
    std::vector<std::vector<Switch>> pairs;
    for (std::size_t i = 0; i < groups.size(); ++i) {
        for (std::size_t j = i + 1; j < groups.size(); ++j) {
            std::vector<Switch> pair = groups[i];
            std::ranges::copy_if(groups[j], std::back_inserter(pair), [&pair](const Switch& one) {
                return std::ranges::none_of(pair, [&one](const Switch& other) { return other.name == one.name; });
            });
            pairs.push_back(std::move(pair));
        }
    }
    return pairs;
}

std::vector<Switch> to_take_out(std::span<const Switch> group) {
    const auto needs = [](const Switch& one, const Switch& other) {
        return std::ranges::find(one.needs, other.bug) != one.needs.end();
    };
    std::vector<Switch> found;
    std::ranges::copy_if(group, std::back_inserter(found),
                         [group](const Switch& one) { return one.bug == group.front().bug; });
    for (std::size_t i = 0; i < found.size(); ++i) {
        const Switch out = found[i];
        std::ranges::copy_if(kSwitches, std::back_inserter(found), [&](const Switch& one) {
            const bool is_out = std::ranges::find(found, one.name, &Switch::name) != found.end();
            // One of the same number may need this one too, as in H12.
            return !is_out && (one.bug == out.bug || (needs(one, out) && !needs(out, one)));
        });
    }
    return found;
}

std::vector<Switch> with_dependents(std::span<const Switch> together) {
    std::vector<Switch> found(together.begin(), together.end());
    for (std::size_t i = 0; i < found.size(); ++i) {
        const std::string_view bug = found[i].bug;
        for (const Switch& one : kSwitches) {
            // One of the same number may need this one too, as in H12.
            const bool needs_it = one.bug == bug || std::ranges::find(one.needs, bug) != one.needs.end();
            if (needs_it && std::ranges::find(found, one.name, &Switch::name) == found.end()) {
                found.push_back(one);
            }
        }
    }
    return found;
}

Fixes all_but(std::span<const Switch> together) {
    Fixes fixes;
    for (const Switch& one : together) {
        one.set(fixes, false);
    }
    return fixes;
}

std::vector<Switch> switches_named(const std::vector<std::string>& names) {
    std::vector<Switch> found;
    for (const std::string& name : names) {
        const std::size_t before = found.size();
        std::ranges::copy_if(kSwitches, std::back_inserter(found),
                             [&name](const Switch& one) { return one.name == name || one.bug == name; });
        if (found.size() == before) {
            return {};
        }
    }
    complete(found);
    return found;
}

MemoryFixes memory_of(const Fixes& fixes) {
    return {.room_begins_right = fixes.core.builtin_needs_reading,
            .mean_catches_up = fixes.hybrid.limit_needs_outside,
            .trim_waits = fixes.hybrid.trim_waits_without_request};
}

FixNote note_for(std::span<const Switch> together) {
    FixNote note{.name = {}, .may_act = {}, .equal_again = all_equal_after(0), .may_differ = {}, .touches = {}};
    std::vector<Condition> conditions;
    for (const Switch& one : together) {
        note.name += (note.name.empty() ? "" : " + ") + std::string{one.name};
        conditions.push_back(one.when());
        note.equal_again = later_of(note.equal_again, one.reach.equal_again);
        note.may_differ = either(note.may_differ, one.reach.may_differ);
        note.touches = either(note.touches, one.reach.touches);
    }
    note.may_act = any_of(std::move(conditions));
    note.memory = memory_of(only_these(together));
    return note;
}

FixNote note_against_all(std::span<const Switch> together) {
    FixNote note = note_for(together);
    note.memory = MemoryFixes{};
    note.original_memory = memory_of(all_but(together));
    return note;
}

Fixes only_these(std::span<const Switch> together) {
    Fixes fixes = kNoFixes;
    for (const Switch& one : together) {
        one.set(fixes, true);
    }
    return fixes;
}

}  // namespace ot3::sim
