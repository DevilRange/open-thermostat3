#include "memory_rule.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "expectation.h"
#include "explained.h"
#include "flow_bounds.h"

namespace ot3::sim {

namespace {

constexpr double kMostTrimK = 8.0;
constexpr std::int64_t kPresetMs = 12 * kSecondMs;  // the demand is computed every 10 s (spec 04, 4.7)

bool is_within(double value, const Temperatures& range, double tolerance_k) {
    return value >= range.lowest_c - tolerance_k && value <= range.highest_c + tolerance_k;
}

/// Hybrid gets the values of this pass (spec 01, 4.2 and 4.7). Otherwise it stands still.
bool is_asked(const Truth& truth, const ThermostatState& state) {
    constexpr std::int64_t kLinkMs = 10 * kSecondMs;
    return truth.settings.algorithm == Algorithm::Hybrid && truth.settings.mode != HeatingMode::Manual &&
           !state.room_failed && !state.link_lost && truth.link_good_ms > kLinkMs;
}

/// The conditions of the reach assist, a little wider (spec 04, 4.13, steps 2 and 3).
bool assist_may_rise(const Truth& truth, const ThermostatState& state) {
    constexpr double kFromTrimK = 7.7;
    constexpr double kFromErrorK = 0.7;
    return static_cast<double>(state.hybrid.trim_k) + error_of(truth, state) * hybrid_gain(truth, state) >=
               kFromTrimK &&
           error_of(truth, state) >= kFromErrorK && state.hybrid_phase != HybridPhase::Rests;
}

}  // namespace

/// The values that the control says it works with are values that came.
std::string MemoryRule::check_inputs(const Truth& truth, const ThermostatState& state) const {
    constexpr double kRoomK = 0.1;
    constexpr double kOutsideK = 0.1;
    constexpr double kFromZeroK = 30.0;
    constexpr double kFilterS = 120.0;  // spec 01, 4.3
    const double begins_k =
        fixes_.room_begins_right ? 0.0 : kFromZeroK * std::exp(-in_seconds(truth.room.good_ms) / kFilterS);
    const auto room_c = static_cast<double>(state.room_c);
    const bool room_comes = truth.room.good_ms > 2 * truth.room.period_ms + kMinuteMs && !truth.room.pending;
    if (!std::isnan(room_c) && room_comes && truth.room_lately && !is_within(room_c, *truth.room_lately, kRoomK) &&
        !(room_c < truth.room_lately->lowest_c && room_c > truth.room_lately->lowest_c - begins_k)) {
        return sentence("room ", room_c, ", but only ", truth.room_lately->lowest_c, " to ",
                        truth.room_lately->highest_c, " came");
    }
    const auto outside_c = static_cast<double>(state.outside_c);
    const bool outside_comes = truth.outside.good_ms > 2 * truth.outside.period_ms + kMinuteMs;
    if (!std::isnan(outside_c) && outside_comes && truth.outside_lately &&
        !is_within(outside_c, *truth.outside_lately, kOutsideK)) {
        return sentence("outside ", outside_c, ", but only ", truth.outside_lately->lowest_c, " to ",
                        truth.outside_lately->highest_c, " came");
    }
    if (is_asked(truth, state) && outside_comes && state.hybrid.on_fallback) {
        return "Hybrid works without an outside value, but it comes";
    }
    return {};
}

/// Spec 01, 4.5. What moves it otherwise has a rule of its own: a restart (KeptIntegral), or new limits and settings.
std::string MemoryRule::check_integral(const Truth& truth, const ThermostatState& state, bool rests) {
    const UserSettings& settings = truth.settings;
    const auto integral_c = static_cast<double>(state.integral_c);
    const bool decides = settings.mode == HeatingMode::Heat && settings.algorithm == Algorithm::Pid &&
                         !state.room_failed && !state.link_lost && !std::isnan(state.room_c) && !std::isnan(integral_c);
    const bool goes_on = limits_are_settled(truth) && std::min(truth.settings_age_ms, truth.running_ms) > kMinuteMs;
    const bool is_settled = pid_decides_.update(truth.now_ms, decides) > kMinuteMs && goes_on;
    const double step_c =
        decides ? static_cast<double>(settings.ki) * error_of(truth, state) * in_seconds(truth.tick_ms) : 0.0;
    // A pass of the control adds a whole second at once, also the first one with a wild room value.
    const double ahead_c = (step_c - std::exchange(integral_step_c_, step_c)) / in_seconds(truth.tick_ms);
    const double lowest_c = std::min(step_c, 0.0) + std::min(ahead_c, 0.0);
    const double highest_c = std::max(step_c, 0.0) + std::max(ahead_c, 0.0);
    if (!goes_on) {
        integral_.accept(integral_c);
    } else if (!is_settled) {
        integral_.wait(lowest_c, highest_c);  // with a failed sensor it stands still
    } else if (!integral_.follows(integral_c, lowest_c, highest_c, truth.tick_ms)) {
        return sentence("integral ", integral_c, " after a step of ", integral_.last_move_k(),
                        " K, but the room gives ", step_c, " K in this tick");
    }
    return is_settled ? check_pid_output(truth, state, rests) : "";
}

/// Integral and room give the flow setpoint, and an output at the floor means "no heating" (spec 01, 4.5 and 4.8).
std::string MemoryRule::check_pid_output(const Truth& truth, const ThermostatState& state, bool rests) {
    constexpr double kToleranceK = 0.5;
    constexpr double kRoomK = 0.02;
    const double gain = static_cast<double>(truth.settings.kp);
    const double wanted_c = static_cast<double>(state.integral_c) + gain * error_of(truth, state);
    const double tolerance_k = kToleranceK + gain * kRoomK;
    const bool heats = !rests && wanted_c > pid_floor(truth, truth.highest_flow_c) + tolerance_k;
    const double flow_c = heats ? limited_flow(wanted_c, truth) : kIdleFlowC;
    const double off_k = std::abs(static_cast<double>(state.flow_setpoint_c) - flow_c);
    if (output_is_wrong_.update(truth.now_ms, heats && (!state.heating || off_k > tolerance_k)) <= kMinuteMs) {
        return {};
    }
    return sentence("integral and room give a flow setpoint of ", flow_c, ", but heating ", state.heating, " with ",
                    state.flow_setpoint_c);
}

/// Hybrid's filters begin with the first value and stay until the thermostat starts again (spec 04, 4.2). False if they
/// begin with a temperature that never came.
bool MemoryRule::begin_filters(std::int64_t now_ms, double short_c, double long_c) {
    constexpr double kToleranceK = 0.5;
    if (!outside_came_ || !is_within(short_c, *outside_came_, kToleranceK) ||
        !is_within(long_c, *outside_came_, kToleranceK)) {
        return false;
    }
    filters_ = {
        .first_c = short_c, .second_c = short_c, .mean_c = long_c, .shown_short_c = short_c, .shown_long_c = long_c};
    outside_ms_ = now_ms;
    return true;
}

/// Spec 04, 4.2, and with the fix of B186 (04, H9) the first value after a gap of more than 4 h counts for the
/// whole gap in the long mean. In the filters a gap counts as 10 s at most (04, 4.1).
void MemoryRule::follow_outside(const Truth& truth, double outside_c, double long_c) {
    constexpr double kShortS = 2.0 * 3600.0;
    constexpr double kLongS = 25.0 * 3600.0;
    constexpr double kLongestStepS = 10.0;
    constexpr std::int64_t kLostMs = 4 * kHourMs;
    const std::int64_t gap_ms = truth.now_ms - outside_ms_;
    outside_ms_ = truth.now_ms;
    const double step_s = std::min(in_seconds(gap_ms), kLongestStepS);
    OutsideFilters& filters = *filters_;
    filters.first_c += (outside_c - filters.first_c) * step_s / kShortS;
    filters.second_c += (filters.first_c - filters.second_c) * step_s / kShortS;
    const double as_before_c = filters.mean_c + (outside_c - filters.mean_c) * step_s / kLongS;
    const double caught_up_c =
        filters.mean_c + (outside_c - filters.mean_c) * std::min(in_seconds(gap_ms) / kLongS, 1.0);
    // Within a minute of the 4 hours both are right.
    const bool is_close = std::abs(gap_ms - kLostMs) <= kMinuteMs;
    const bool is_nearer = std::abs(long_c - caught_up_c) < std::abs(long_c - as_before_c);
    const bool catches_up = fixes_.mean_catches_up && (is_close ? is_nearer : gap_ms > kLostMs);
    filters.mean_c = catches_up ? caught_up_c : as_before_c;
    if (catches_up) {
        filters.caught_up_ms = truth.now_ms;
        filters.before_that_c = as_before_c;
    }
}

/// In every tick. Without a question to Hybrid its filters stand still, and then they go on from there. With a failed
/// sensor, on a bad line and at both ends of a pause it is not known here whether it was asked. Then the filters say so
/// by moving; how far they may move is still computed here.
std::string MemoryRule::keep_filters(const Truth& truth, const ThermostatState& state, bool asked) {
    const auto outside_c = static_cast<double>(state.outside_c);
    const auto short_c = static_cast<double>(state.hybrid.outside_short_c);
    const auto long_c = static_cast<double>(state.hybrid.outside_long_c);
    if (!std::isnan(outside_c)) {
        const Temperatures before = outside_came_.value_or(Temperatures{.lowest_c = outside_c, .highest_c = outside_c});
        outside_came_ = {.lowest_c = std::min(before.lowest_c, outside_c),
                         .highest_c = std::max(before.highest_c, outside_c)};
    }
    if (std::isnan(short_c) || std::isnan(long_c)) {
        return std::exchange(filters_, std::nullopt) ? "outside filters are gone without a restart" : "";
    }
    if (!filters_) {
        return begin_filters(truth.now_ms, short_c, long_c)
                   ? ""
                   : sentence("outside filters begin with ", short_c, " and ", long_c, ", which never came");
    }
    const bool have_moved = short_c != filters_->shown_short_c || long_c != filters_->shown_long_c;
    filters_->shown_short_c = short_c;
    filters_->shown_long_c = long_c;
    if (!std::isnan(outside_c) && (asked || have_moved)) {
        follow_outside(truth, outside_c, long_c);
    }
    return {};
}

/// Spec 04, 4.2 and 4.10, step 5.
std::string MemoryRule::check_outside(const Truth& truth, const ThermostatState& state) const {
    constexpr double kToleranceK = 0.5;
    if (!filters_) {
        return {};
    }
    const auto short_c = static_cast<double>(state.hybrid.outside_short_c);
    const auto long_c = static_cast<double>(state.hybrid.outside_long_c);
    const OutsideFilters& filters = *filters_;
    const double expected_c = 2.0 * filters.first_c - filters.second_c;
    if (std::abs(short_c - expected_c) > kToleranceK) {
        return sentence("short outside filter ", short_c, ", but the values give ", expected_c);
    }
    // The main loop has the value, and the boiler's task takes it in its next pass.
    constexpr std::int64_t kNextPassMs = 3 * kSecondMs;
    const bool may_be_later =
        truth.now_ms - filters.caught_up_ms <= kNextPassMs && std::abs(long_c - filters.before_that_c) <= kToleranceK;
    if (std::abs(long_c - filters.mean_c) > kToleranceK && !may_be_later) {
        return sentence("long outside filter ", long_c, ", but the values give ", filters.mean_c);
    }
    // Hybrid is asked every 1000 ms and at once after a new target, not with another algorithm or in manual mode
    // (spec 04, section 6). So a new target counts in its next pass, and after a pause it still shows its last answer
    // until then.
    if (truth.now_ms - asked_anew_ms_ <= kNextPassMs) {
        return {};
    }
    constexpr double kLimitBelowTargetK = 4.0;  // 3, and 1 of hysteresis
    constexpr double kEndsAtK = 1.0;
    if (state.hybrid_phase == HybridPhase::Limited &&
        (filters.mean_c < static_cast<double>(truth.settings.room_setpoint_c) - kLimitBelowTargetK - kToleranceK ||
         error_of(truth, state) > kEndsAtK + kToleranceK)) {
        return sentence("too warm outside for heating with ", filters.mean_c, " in the long filter");
    }
    return {};
}

/// A preset makes the demand go on without a jump, within the limits of the trim (spec 04, 4.4 and 4.6).
bool MemoryRule::is_preset(const Truth& truth, const ThermostatState& state) const {
    constexpr double kSameK = 0.7;
    if (truth.now_ms - event_ms_ > kPresetMs + 2 * truth.tick_ms) {
        return false;
    }
    const double curve_c = hybrid_curve(truth, state);
    if (!demand_is_known_ || std::isnan(curve_c)) {
        return true;
    }
    const double expected_k =
        std::clamp(demand_before_c_ - curve_c - gain_before_ * error_of(truth, state), -kMostTrimK, kMostTrimK);
    return std::abs(static_cast<double>(state.hybrid.trim_k) - expected_k) <= kSameK;
}

/// Spec 04, 4.4, step 4.
std::string MemoryRule::check_trim(const Truth& truth, const ThermostatState& state) {
    const auto trim_k = static_cast<double>(state.hybrid.trim_k);
    const double step_k = trim_speed(truth, state) * in_seconds(truth.tick_ms);
    if (trim_.follows(trim_k, std::min(step_k, 0.0), std::max(step_k, 0.0), truth.tick_ms)) {
        return {};
    }
    if (is_preset(truth, state)) {
        trim_.accept(trim_k);
        return {};
    }
    return sentence("trim ", trim_k, " after a step of ", trim_.last_move_k(), " K, but the room gives ", step_k,
                    " K in this tick");
}

/// By 1 K at three in the morning, in the direction of the trim of the night (spec 04, 4.13).
bool MemoryRule::is_nightly_step(const Truth& truth, double move_k) const {
    constexpr int kHour = 3;
    constexpr double kStepK = 1.02;
    constexpr double kFromK = 0.6;  // 0.7, and a reserve
    constexpr std::int64_t kOnceMs = 20 * kHourMs;
    const double mean_k = night_s_ > 0.0 ? night_sum_ / night_s_ : 0.0;
    return truth.input->clock.valid && truth.input->clock.hour == kHour && std::abs(move_k) <= kStepK &&
           truth.now_ms - nightly_step_ms_ > kOnceMs && move_k * mean_k > 0.0 && std::abs(mean_k) >= kFromK;
}

void MemoryRule::add_night(const Truth& truth, const ThermostatState& state) {
    constexpr int kFromHour = 22;
    constexpr int kUntilHour = 7;
    constexpr std::int64_t kSettledMs = 3 * kHourMs;
    const int hour = truth.input->clock.valid ? int{truth.input->clock.hour} : -1;
    const bool is_night = hour >= 0 && (hour >= kFromHour || hour < kUntilHour);
    if (hour_ == 3 && hour == 4) {
        night_sum_ = 0.0;
        night_s_ = 0.0;
    }
    hour_ = hour;
    const double curve_c = hybrid_curve(truth, state);
    if (is_night && state.heating && flow_is_demand(state.hybrid_phase) && std::abs(error_of(truth, state)) <= 1.0 &&
        truth.now_ms - target_ms_ >= kSettledMs && !std::isnan(curve_c)) {
        night_sum_ += (hybrid_demand(truth, state) - curve_c) * in_seconds(truth.tick_ms);
        night_s_ += in_seconds(truth.tick_ms);
    }
}

/// The learned flow and what the reach assist adds to it (spec 04, 4.13).
std::string MemoryRule::check_design(const Truth& truth, const ThermostatState& state) {
    constexpr double kPerSecondK = 0.1 / 60.0;
    const double step_k = kPerSecondK * in_seconds(truth.tick_ms);
    const double rise_k = assist_may_rise(truth, state) ? step_k : 0.0;
    const auto design_c = static_cast<double>(state.hybrid.design_flow_c);
    if (!design_.follows(design_c, 0.0, rise_k, truth.tick_ms)) {
        if (!is_nightly_step(truth, design_.last_move_k())) {
            return sentence("learned flow ", design_c, " after a step of ", design_.last_move_k(), " K");
        }
        design_.accept(design_c);
        nightly_step_ms_ = truth.now_ms;
    }
    const auto assist_k = static_cast<double>(state.hybrid.assist_k);
    if (assist_k != 0.0 && !assist_.follows(assist_k, -step_k, rise_k, truth.tick_ms)) {
        return sentence("reach assist ", assist_k, " K after a step of ", assist_.last_move_k(), " K");
    }
    if (assist_k == 0.0) {
        assist_.accept(0.0);
    }
    return {};
}

/// After a restart: what was saved in the last day (spec 04b, 4.1), or nothing learned yet.
std::string MemoryRule::check_start(const ThermostatState& state) const {
    constexpr double kDesignFlowC = 55.0;
    constexpr double kSameK = 0.02;
    const auto is_possible = [](double value, const RecentRange& kept, double fresh) {
        return std::abs(value - fresh) <= kSameK ||
               (!kept.empty() && value >= kept.lowest() - kSameK && value <= kept.highest() + kSameK);
    };
    if (!is_possible(static_cast<double>(state.hybrid.trim_k), kept_trim_k_, 0.0)) {
        return sentence("trim ", state.hybrid.trim_k, " after a restart");
    }
    if (!is_possible(static_cast<double>(state.hybrid.design_flow_c), kept_design_c_, kDesignFlowC)) {
        return sentence("learned flow ", state.hybrid.design_flow_c, " after a restart");
    }
    return {};
}

void MemoryRule::remember(const Truth& truth, const ThermostatState& state) {
    constexpr std::int64_t kKeptMs = 24 * kHourMs;
    const double curve_c = hybrid_curve(truth, state);
    if (truth.now_ms - event_ms_ > kPresetMs + 2 * truth.tick_ms) {  // else the demand from before the event counts
        demand_is_known_ = !std::isnan(curve_c) && !state.hybrid.on_fallback;
        demand_before_c_ = hybrid_demand(truth, state);
        gain_before_ = hybrid_gain(truth, state);
    }
    kept_trim_k_.add(truth.now_ms, static_cast<double>(state.hybrid.trim_k));
    kept_trim_k_.forget_before(truth.now_ms - kKeptMs);
    kept_design_c_.add(truth.now_ms, static_cast<double>(state.hybrid.design_flow_c));
    kept_design_c_.forget_before(truth.now_ms - kKeptMs);
}

void MemoryRule::begin_after_start(const Truth& truth, const ThermostatState& state) {
    has_started_ = true;
    trim_.begin(static_cast<double>(state.hybrid.trim_k));
    design_.begin(static_cast<double>(state.hybrid.design_flow_c));
    assist_.begin(0.0);
    burner_ = BurnerMemory{state.hybrid};
    outside_came_.reset();
    filters_.reset();
    target_c_ = truth.settings.room_setpoint_c;
    event_ms_ = truth.now_ms;
}

/// What lets the trim be set anew or the night begin again.
void MemoryRule::note_events(const Truth& truth, const ThermostatState& state, bool begins) {
    constexpr float kMovedK = 0.5F;
    constexpr float kMovedAtNightK = 0.3F;
    const float moved_k = std::abs(truth.settings.room_setpoint_c - target_c_);
    if (begins) {
        demand_is_known_ = false;
    }
    if (begins || moved_k > 0.0F) {
        asked_anew_ms_ = truth.now_ms;
    }
    if (begins || moved_k > kMovedK || (was_on_fallback_ && !state.hybrid.on_fallback)) {
        event_ms_ = truth.now_ms;
    }
    if (moved_k > kMovedAtNightK) {
        target_ms_ = truth.now_ms;
    }
    target_c_ = truth.settings.room_setpoint_c;
    was_on_fallback_ = state.hybrid.on_fallback;
}

std::string MemoryRule::check(const Truth& truth, const ThermostatState& state, bool rests) {
    has_started_ = has_started_ && truth.running_ms > running_ms_;  // else it is another start
    running_ms_ = truth.running_ms;
    if (truth.running_ms <= 0) {
        filters_.reset();
        return {};
    }
    std::string found = check_inputs(truth, state);
    if (const std::string integral = check_integral(truth, state, rests); found.empty()) {
        found = integral;
    }
    if (std::isnan(state.hybrid.design_flow_c)) {
        return found;  // no Hybrid
    }
    const bool asked = is_asked(truth, state);
    const bool begins = asked && !was_asked_;
    was_asked_ = asked;
    if (!has_started_) {
        found = found.empty() ? check_start(state) : found;
        begin_after_start(truth, state);
    }
    note_events(truth, state, begins);
    // In every tick: what moves in a pause of Hybrid would look like a jump at its end.
    std::vector<std::string> more{keep_filters(truth, state, asked), check_design(truth, state)};
    if (asked) {
        more.insert(more.end(), {check_outside(truth, state), check_trim(truth, state), burner_.check(truth, state)});
        add_night(truth, state);
    }
    for (const std::string& each : more) {
        found = found.empty() ? each : found;
    }
    remember(truth, state);
    return found;
}

}  // namespace ot3::sim
