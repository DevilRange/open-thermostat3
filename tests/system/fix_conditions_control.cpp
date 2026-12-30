#include <algorithm>
#include <cmath>

#include "boiler.h"
#include "fix_conditions.h"
#include "fix_memory.h"
#include "rules.h"

namespace ot3::sim {

namespace {

constexpr double kNoLimitC = 10.0;  // CH min and CH max up to this mean "none"
constexpr std::int64_t kNextPassesMs = 3 * kSecondMs;
constexpr std::int64_t kLimitsAnsweredMs = 100 * kSecondMs;  // IDs 49 and 57 have both been answered (85 s)
constexpr std::uint32_t kHalfRange = 0x80000000U;            // 24.9 days in milliseconds

constexpr std::int64_t kBoostEndsMs = 75 * kMinuteMs;  // the last one starts at 02:59 and lasts an hour

/// The weekly boost only starts in the hour from 02:00 (spec 01, 4.11).
bool may_start_boost(const Truth& truth) {
    constexpr int kBoostHour = 2;
    return truth.settings.legionella_boost && truth.input->clock.valid &&
           truth.input->clock.weekday == truth.settings.legionella_weekday && truth.input->clock.hour == kBoostHour;
}

}  // namespace

Condition never() {
    return [](const Truth& /*truth*/, const ThermostatState& /*original*/) { return false; };
}

Condition off_with_failed_sensor() {
    return [lately = Lately{kNextPassesMs}](const Truth& truth, const ThermostatState& original) mutable {
        const UserSettings& settings = truth.settings;
        const bool acts = original.room_failed && settings.mode == HeatingMode::Off && settings.heat_on_sensor_failure;
        return lately.update(truth.now_ms, acts);
    };
}

Condition no_room_value_yet() {
    return [lately = Lately{kNextPassesMs}](const Truth& truth, const ThermostatState& original) mutable {
        return lately.update(truth.now_ms, std::isnan(original.room_c));
    };
}

/// Only where "off" is decided: PID, Hybrid, lost link and heating not enabled (design decision 40). Never for a
/// request of the curve, of constant flow, manual mode or the fail-safe. The original then sends CH min, or the highest
/// flow if that is lower, so with a higher setpoint nothing differs.
Condition idle_with_ch_min() {
    return [lately = Lately{kNextPassesMs}](const Truth& truth, const ThermostatState& original) mutable {
        constexpr double kRoundingK = 0.05;
        const UserSettings& settings = truth.settings;
        const auto ch_min_c = static_cast<double>(settings.ch_min_c);
        const bool is_lifted =
            ch_min_c >= kNoLimitC && static_cast<double>(original.flow_setpoint_c) <= ch_min_c + kRoundingK;
        const bool not_enabled = settings.mode == HeatingMode::Off || settings.mode == HeatingMode::Cool;
        const bool can_be_idle = settings.algorithm == Algorithm::Pid || settings.algorithm == Algorithm::Hybrid;
        bool is_idle = settings.mode != HeatingMode::Manual && can_be_idle;
        if (original.room_failed) {
            is_idle = settings.mode != HeatingMode::Manual && !settings.heat_on_sensor_failure;
        }
        return lately.update(truth.now_ms, is_lifted && (original.link_lost || not_enabled || is_idle));
    };
}

Condition filter_factor_unusable() {
    return [](const Truth& truth, const ThermostatState& /*original*/) {
        const float factor = truth.settings.room_filter_factor;
        return !(factor > 0.0F && factor <= 1.0F);
    };
}

Condition ch_max_is_10() {
    return [](const Truth& truth, const ThermostatState& /*original*/) {
        return std::floor(static_cast<double>(truth.settings.ch_max_c)) == kNoLimitC;
    };
}

Condition limits_changed() {
    return [ch_min_c = 0.0F, ch_max_c = 0.0F, floor_c = 0.0F, open = false, since_ms = std::int64_t{0}](
               const Truth& truth, const ThermostatState& /*original*/) mutable {
        const UserSettings& settings = truth.settings;
        const bool changed =
            settings.ch_min_c != ch_min_c || settings.ch_max_c != ch_max_c || settings.pid_floor_c != floor_c;
        const bool any_limit = settings.ch_min_c != 0.0F || settings.ch_max_c != 0.0F || settings.pid_floor_c != 0.0F;
        const bool starts = any_limit && truth.running_ms <= truth.tick_ms;
        ch_min_c = settings.ch_min_c;
        ch_max_c = settings.ch_max_c;
        floor_c = settings.pid_floor_c;
        if (changed || starts) {
            open = true;
            since_ms = truth.now_ms;
        }
        // A simple boiler does not know the two IDs, so the original never takes the new limits over.
        const bool answered = truth.now_ms - since_ms > kLimitsAnsweredMs && truth.link_good_ms > kLimitsAnsweredMs &&
                              !truth.knobs->is_on(Knob::BoilerSimple);
        open = open && !answered;
        return open;
    };
}

/// Hybrid can call for heat while heating is not enabled (frost protection). The original forgets to end that call when
/// something else decides next.
Condition hybrid_call_left_over() {
    return [called = false](const Truth& truth, const ThermostatState& original) mutable {
        const UserSettings& settings = truth.settings;
        const bool failed_off = original.room_failed && !settings.heat_on_sensor_failure;
        const bool not_enabled = settings.mode == HeatingMode::Off || settings.mode == HeatingMode::Cool ||
                                 (settings.mode == HeatingMode::Heat && failed_off);
        if (settings.algorithm == Algorithm::Hybrid && not_enabled && !original.link_lost) {
            called = original.heating;
            return false;
        }
        called = called && truth.running_ms > 0;
        return called;
    };
}

Condition boost_ended_24_days_ago() {
    return [boosts = false](const Truth& truth, const ThermostatState& /*original*/) mutable {
        boosts = boosts || truth.settings.legionella_boost;
        return boosts && truth.input->now_ms >= kHalfRange;
    };
}

/// The fault is in what is stored: it is as old as the day on which the counter passed its half. It shows after a
/// start, until a run was long enough to store the value again.
Condition restart_after_24_days() {
    return [is_old = false, take_over = TakeOver{}, online = Duration{}](const Truth& truth,
                                                                         const ThermostatState& /*original*/) mutable {
        constexpr std::int64_t kStoredAgainMs = 2 * kHourMs;
        const bool takes = take_over.update(truth, false);
        const bool shows = is_old && takes;
        const bool is_past_half = truth.input->now_ms >= kHalfRange;
        // The original stores only with a network (B155).
        const std::int64_t online_ms = online.update(truth.now_ms, truth.running_ms > 0 && truth.input->network);
        is_old = is_past_half || (is_old && online_ms < kStoredAgainMs);
        return shows;
    };
}

Condition boost_below_setpoint() {
    return [lately = Lately{kBoostEndsMs}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr double kBoostC = 60.0;
        const bool above = static_cast<double>(truth.settings.hot_water_setpoint_c) > kBoostC;
        return lately.update(truth.now_ms, above && may_start_boost(truth));
    };
}

Condition legionella_after_day_127() {
    return [lately = Lately{kBoostEndsMs}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr int kLastGoodDay = 127;
        return lately.update(truth.now_ms, may_start_boost(truth) && truth.input->clock.day_of_year > kLastGoodDay);
    };
}

/// The original decides by the value whether it belongs to the PID or is the trim of Hybrid. What it has taken over
/// wrongly stays in the integral or in the trim.
Condition small_integral_restored() {
    return [take_over = TakeOver{}, may_be_small = false](const Truth& truth, const ThermostatState& original) mutable {
        constexpr double kLargestTrim = 15.5;
        const bool restored = take_over.update(truth, false) && may_be_small;
        const bool small = truth.running_ms > 0 && static_cast<double>(original.integral_c) < kLargestTrim;
        may_be_small = may_be_small || small || truth.settings.algorithm == Algorithm::Hybrid;
        return restored;
    };
}

Condition stored_integral_doubtful() {
    return [starts = StartWatch{}, take_over = TakeOver{}, ran_ms = std::int64_t{0}, last_ms = std::int64_t{0},
            doubtful = false](const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr std::int64_t kLongPauseMs = 11 * kHourMs;  // a message older than 12 h is dropped
        const bool takes = take_over.update(truth, true);
        if (truth.running_ms <= 0) {
            return false;
        }
        if (starts.update(truth)) {
            // Published once an hour at most as long as the integral stays the same, by the original only once.
            doubtful = ran_ms > kHourMs - kMinuteMs || truth.now_ms - last_ms > kLongPauseMs;
        }
        doubtful = doubtful || !truth.input->clock.valid || !truth.input->network;
        ran_ms = truth.running_ms;
        last_ms = truth.now_ms;
        return takes && doubtful;
    };
}

Condition counter_wraps() {
    return [wrap = WrapWatch{}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        return wrap.update(truth);
    };
}

Condition hot_water_off() {
    return [](const Truth& truth, const ThermostatState& /*original*/) { return !truth.settings.hot_water; };
}

/// The original keeps the low limit until the user sets another one that is sent.
Condition written_limit_removed() {
    return [written = false, removed = false](const Truth& truth, const ThermostatState& /*original*/) mutable {
        const double limit_c = std::floor(static_cast<double>(truth.settings.ch_max_c));
        const bool is_sent = limit_c >= 1.0 && limit_c <= (*truth.knobs)[Knob::BoilerUpperC];
        const bool is_limit = is_sent && limit_c > kNoLimitC;
        removed = !is_limit && (removed || written || is_sent);
        written = written || is_sent;
        return removed;
    };
}

}  // namespace ot3::sim
