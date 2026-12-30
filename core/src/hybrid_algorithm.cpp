#include "ot3/hybrid_algorithm.h"

#include <algorithm>

#include "ot3/hybrid_math.h"

namespace ot3::hybrid {
namespace {

bool is_plausible_lowest_flow(float flow_c) {
    constexpr float kLowest = 30.0F;  // spec 04b, 4.1
    constexpr float kHighest = 90.0F;
    return kLowest < flow_c && flow_c < kHighest;
}

bool are_plausible_hours(float hours) {
    constexpr float kMost = 1'000'000.0F;  // spec 04b, 4.1
    return 0.0F < hours && hours < kMost;
}

}  // namespace

Algorithm::Algorithm(const Settings& settings, const HybridDeviations& deviations)
    : end_times_are_cleared_(deviations.end_times_are_cleared),
      reset_forgets_everything_(deviations.reset_forgets_everything),
      restore_sets_hours_(deviations.restore_sets_hours),
      learned_values_follow_settings_(deviations.learned_values_follow_settings),
      demand_(deviations),
      window_(deviations),
      governor_(deviations),
      learner_(deviations),
      statistics_(deviations) {
    apply(settings);
}

void Algorithm::apply(const Settings& settings) {
    settings_ = settings;
    demand_.apply(settings);
}

float Algorithm::time_step(std::uint32_t now_ms) const {
    constexpr float kLongestS = 10.0F;  // spec 04, 4.1
    const float elapsed = last_call_.is_set() ? to_seconds(last_call_.elapsed_ms(now_ms)) : 1.0F;
    return std::min(elapsed, kLongestS);
}

const Result& Algorithm::step(const Inputs& inputs) {
    constexpr float kSetbackK = -1.0F;  // spec 04, 4.6

    const std::uint32_t now = inputs.now_ms;
    const BoilerSample& boiler = inputs.boiler;
    const Pass pass{
        .in = inputs,
        .dt_s = time_step(now),
        .error_k = inputs.target_c - inputs.room_c,
        .ch_burning = boiler.flame && boiler.ch_active && !boiler.hot_water_active,
        .new_sensor = sensor_change_.step(now, inputs.room_sensor),
    };
    if (pass.dt_s <= 0.0F) {
        return result_;
    }
    last_call_.set(now);
    clear_ended_times(now);

    demand_.follow_outside(pass, settings_);
    const float target_change = demand_.follow_target(pass, settings_, learner_.design_flow_c(settings_));
    if (settings_.quick_setback && target_change <= kSetbackK && pass.error_k < 0.0F) {
        governor_.start_coasting();
    }
    demand_.step(pass, settings_, learner_.design_flow_c(settings_),
                 {
                     .hold = governor_.holds_trim(),
                     .no_request = governor_.has_no_demand(),
                     .held_back = result_.window_open || result_.decision.heating_limited,
                 });
    window_.step(pass, settings_);
    const bool window_open = window_.open(now);
    const OutsideFilter& outside = demand_.outside();
    result_.decision =
        governor_.step(pass, settings_, window_open ? kNoValue : demand_.demand_c(), outside.mean_for_limit_c(now));
    result_.curve_c = demand_.curve_c();
    result_.trim_k = demand_.trim_k();
    result_.outside_now_c = outside.current_c();
    result_.outside_mean_c = outside.mean_c();
    result_.on_fallback = !outside.valid(now);
    result_.window_open = window_open;

    const bool learning_held = boiler.hot_water_active || inputs.sensor_failed || !known(inputs.room_c) ||
                               window_open || demand_.target_changed_recently(now);
    result_.reach_assist = learner_.step(pass, settings_, result_.decision, result_.trim_k, learning_held);
    statistics_.step(pass);
    return result_;
}

void Algorithm::clear_ended_times(std::uint32_t now_ms) {
    if (end_times_are_cleared_) {
        window_.clear_if_ended(now_ms);
        governor_.clear_ended_defrost(now_ms);
    }
}

LearnedValues Algorithm::learned() const {
    return {
        learner_.learned_flow_c(),         demand_.trim_integral_k(), governor_.burns().steady_flow_c(),
        governor_.burns().lowest_flow_c(), governor_.demand_hours(),
    };
}

void Algorithm::restore(const LearnedValues& values) {
    learner_.set_learned_flow(values.design_flow_c);
    set_trim_integral(values.trim_integral_k);
    if (known(values.steady_flow_c)) {
        governor_.burns().set_steady_flow(values.steady_flow_c);
    }
    if (is_plausible_lowest_flow(values.lowest_flow_c)) {
        set_lowest_flow(values.lowest_flow_c);
    }
    if (are_plausible_hours(values.demand_hours)) {
        governor_.set_demand_hours(values.demand_hours + (restore_sets_hours_ ? 0.0F : governor_.demand_hours()));
    }
}

void Algorithm::take_over(const LearnedChanges& changes) {
    if (!learned_values_follow_settings_) {
        return;
    }
    if (changes.design_flow_c) {
        learner_.set_learned_flow(*changes.design_flow_c);
        learner_.end_assist();
    }
    if (changes.steady_flow_c) {
        governor_.burns().set_steady_flow(*changes.steady_flow_c);
    }
    if (changes.lowest_flow_c) {
        set_lowest_flow(is_plausible_lowest_flow(*changes.lowest_flow_c) ? *changes.lowest_flow_c : kNoValue);
    }
    if (changes.demand_hours) {
        governor_.set_demand_hours(are_plausible_hours(*changes.demand_hours) ? *changes.demand_hours : 0.0F);
    }
}

bool has_any(const LearnedChanges& changes) {
    return changes.design_flow_c || changes.steady_flow_c || changes.lowest_flow_c || changes.demand_hours;
}

LearnedChanges joined(const LearnedChanges& earlier, const LearnedChanges& later) {
    return {
        .design_flow_c = later.design_flow_c ? later.design_flow_c : earlier.design_flow_c,
        .steady_flow_c = later.steady_flow_c ? later.steady_flow_c : earlier.steady_flow_c,
        .lowest_flow_c = later.lowest_flow_c ? later.lowest_flow_c : earlier.lowest_flow_c,
        .demand_hours = later.demand_hours ? later.demand_hours : earlier.demand_hours,
    };
}

void Algorithm::reset_learned() {
    restore({});
    learner_.end_assist();
    if (reset_forgets_everything_) {
        governor_.burns().set_steady_flow(kNoValue);
        governor_.burns().set_lowest_flow(kNoValue);
        governor_.set_demand_hours(0.0F);
    }
}

void Algorithm::forget_learned_flow() {
    LearnedValues kept = learned();
    kept.design_flow_c = kNoValue;
    restore(kept);
    learner_.end_assist();
}

}  // namespace ot3::hybrid
