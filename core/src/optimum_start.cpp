#include "ot3/optimum_start.h"

#include <algorithm>
#include <cmath>

#include "ot3/warm_up_rate.h"

namespace ot3::schedule {

namespace {

constexpr float kFirstRate = 30.0F;
constexpr float kNearK = 0.2F;        // closer than this counts as reached
constexpr float kLearnAboveK = 0.3F;  // smaller deficits teach nothing
constexpr float kMovedK = 0.3F;       // the setpoint was changed by someone else
constexpr float kSecondsPerMinute = 60.0F;

/// The setting stands below the lowest rate as long as nothing was learned.
float usable_rate(float stored_rate) {
    return stored_rate < kLowestRate ? kFirstRate : stored_rate;
}

}  // namespace

float lead_minutes(float minutes_per_k, float deficit_k, float outside_c, float most_minutes) {
    constexpr float kMildOutsideC = 15.0F;  // the rate is meant for this outside temperature
    constexpr float kMorePer25K = 0.6F;
    constexpr float kStepK = 25.0F;
    constexpr float kLeastFactor = 0.5F;
    float factor = 1.0F;
    if (!std::isnan(outside_c)) {
        factor = std::max((((kMildOutsideC - outside_c) * kMorePer25K) / kStepK) + 1.0F, kLeastFactor);
    }
    return std::min(std::max((deficit_k * minutes_per_k) * factor, 0.0F), most_minutes);
}

float learned_rate(float minutes_per_k, float observed) {
    constexpr float kLeastObserved = 1.0F;
    constexpr float kMostObserved = 400.0F;
    constexpr float kOldShare = 0.8F;
    constexpr float kNewShare = 0.2F;
    const bool likely = observed > kLeastObserved && observed < kMostObserved;
    return likely ? std::clamp(std::fma(minutes_per_k, kOldShare, observed * kNewShare), kLowestRate, kHighestRate)
                  : minutes_per_k;
}

OptimumStart::OptimumStart(float stored_rate, bool once_per_point)
    : minutes_per_k_(usable_rate(stored_rate)), once_per_point_(once_per_point) {}

void OptimumStart::take_rate(float stored_rate) {
    minutes_per_k_ = usable_rate(stored_rate);
}

void OptimumStart::forget_rate() {
    minutes_per_k_ = kFirstRate;
}

bool OptimumStart::check(const Input& input) {
    if (!input.enabled) {
        return false;
    }
    if (running_) {
        watch(input);
        return false;
    }
    return begin(input);
}

bool OptimumStart::begin(const Input& input) {
    if (once_per_point_ && started_for_ == input.next) {
        return false;  // the setpoint was changed since then, and that stays until the point
    }
    const float target_c = input.target_c;
    const float deficit_k = target_c - input.room_c;
    if (target_c <= input.setpoint_c + kNearK || deficit_k <= kNearK) {
        return false;
    }
    const float lead_s =
        lead_minutes(minutes_per_k_, deficit_k, input.outside_c, static_cast<float>(input.most_minutes)) *
        kSecondsPerMinute;
    if (!(static_cast<float>(input.next.unix_s - input.now_s) <= lead_s)) {
        return false;
    }
    running_ = true;
    started_s_ = input.now_s;
    started_for_ = input.next;
    target_c_ = target_c;
    deficit_k_ = deficit_k;
    began_on_fallback_ = input.on_fallback;
    began_corrected_ = input.is_corrected;
    return true;
}

/// Ends the early start when the room is warm, when the time of the point has passed or when somebody has changed the
/// setpoint. It keeps the point for which it began, also if the schedule now waits for another one. Only a room that
/// got warm teaches something, and only if one sensor has measured it all the time: two never agree. One that is
/// corrected from now on counts as another one.
void OptimumStart::watch(const Input& input) {
    const bool is_another = input.on_fallback != began_on_fallback_ || input.is_corrected != began_corrected_;
    if (is_another) {
        deficit_k_ = 0.0F;
    }
    const bool reached = target_c_ - kNearK <= input.room_c;
    const bool moved = std::fabs(input.setpoint_c - target_c_) > kMovedK;
    if (!reached && !moved && input.now_s <= started_for_.value_or(input.next).unix_s) {
        return;
    }
    running_ = false;
    if (reached && !moved && deficit_k_ > kLearnAboveK) {
        const float minutes = static_cast<float>(input.now_s - started_s_) / kSecondsPerMinute;
        minutes_per_k_ = learned_rate(minutes_per_k_, minutes / deficit_k_);
    }
}

}  // namespace ot3::schedule
