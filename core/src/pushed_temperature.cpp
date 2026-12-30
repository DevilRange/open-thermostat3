#include "ot3/pushed_temperature.h"

#include <cmath>

#include "ot3/elapsed.h"

namespace ot3::control {

void PushedTemperature::chosen() {
    if (deviations_.silent_sensor_fails) {
        freshness_.source_chosen();
    }
}

PushResult PushedTemperature::push(std::uint32_t now_ms, float value_c, Arrival arrival) {
    if (!is_acceptable(value_c)) {
        return PushResult::OutOfRange;
    }
    if (!enabled_) {
        return PushResult::OtherSource;
    }
    const bool is_kept = arrival == Arrival::Kept && deviations_.kept_values_only_at_start;
    if (is_kept && has_value_) {
        return PushResult::Outdated;
    }
    jump_ignored_ = !jump_ignored_ && has_value_ && !is_kept_ && is_jump(value_c);
    if (jump_ignored_) {
        // The sender is alive, so one wrong value must not make the value in use too old. An expired one stays so.
        if (deviations_.pushed_jump_in_kelvin && reading(now_ms).good) {
            renew(now_ms);
        }
        return PushResult::Jump;
    }
    value_c_ = value_c;
    has_value_ = true;
    is_kept_ = is_kept;
    ++taken_;
    renew(now_ms);
    return PushResult::Taken;
}

void PushedTemperature::renew(std::uint32_t now_ms) {
    value_ms_ = now_ms;
    may_be_ahead_ = true;
    freshness_.value_arrived(now_ms);
}

void PushedTemperature::update(std::uint32_t now_ms) {
    may_be_ahead_ = may_be_ahead_ && is_ahead_of(now_ms);
    freshness_.update(now_ms);
}

bool PushedTemperature::is_ahead_of(std::uint32_t now_ms) const {
    return now_ms != value_ms_ && stamp_age_ms(now_ms, value_ms_) == 0;
}

bool PushedTemperature::is_acceptable(float value_c) const {
    return deviations_.pushed_range_checked ? contains(kReportedRange, value_c) : !std::isnan(value_c);
}

bool PushedTemperature::is_jump(float value_c) const {
    const float change_k = std::fabs(value_c_ - value_c);
    if (deviations_.pushed_jump_in_kelvin) {
        constexpr float kLargestChangeK = 10.0F;  // the same as 50 % at 20 degrees
        return change_k > kLargestChangeK;
    }
    // As the original: a change of more than 50 %, which never happens for values below 0.
    constexpr float kPercent = 100.0F;
    constexpr float kLargestChangePercent = 50.0F;
    return std::fabs(value_c_) >= 1.0F && change_k * (kPercent / value_c_) > kLargestChangePercent;
}

SensorReading PushedTemperature::reading(std::uint32_t now_ms) const {
    // As the original: a value noted at time 0 is none, and one that is 49.7 days old is fresh again (H23). It reads
    // the clock here, so that no value is later than that; ours can be later than the pass in which it came.
    const std::uint32_t silent_ms = may_be_ahead_ ? stamp_age_ms(now_ms, value_ms_) : elapsed_ms(now_ms, value_ms_);
    const bool good_in_original = value_ms_ != 0 && silent_ms <= limit_ms_;
    const bool good = deviations_.pushed_failure_latched ? freshness_.fresh() : good_in_original;
    // In the original an old value has failed as soon as the source is chosen. Now a new value gets its time first.
    const bool waits_for_new = deviations_.silent_sensor_fails && !freshness_.fresh();
    const bool ready = freshness_.expired() || (has_value_ && !waits_for_new);
    return {.ready = ready, .good = good, .value_c = value_c_};
}

}  // namespace ot3::control
