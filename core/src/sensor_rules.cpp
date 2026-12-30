#include "ot3/sensor_rules.h"

#include <algorithm>
#include <cmath>

#include "ot3/elapsed.h"

namespace ot3::control {

std::optional<float> offset_from_steps(std::int8_t steps) {
    constexpr float kStepK = 0.05F;
    constexpr float kLargestOffsetK = 6.3F;
    const float offset_k = static_cast<float>(steps) * kStepK;
    if (std::fabs(offset_k) > kLargestOffsetK) {
        return std::nullopt;
    }
    return offset_k;
}

void Freshness::source_chosen() {
    if (!fresh()) {
        state_ = State::NotStarted;
    }
}

void Freshness::value_arrived(std::uint32_t now_ms) {
    since_ms_ = now_ms;
    value_ms_ = now_ms;
    is_oldest_ = false;
    state_ = State::Fresh;
}

std::optional<std::uint32_t> Freshness::age_ms(std::uint32_t now_ms) const {
    if (!value_ms_.has_value()) {
        return std::nullopt;
    }
    return is_oldest_ ? kOldestMs : std::min(stamp_age_ms(now_ms, *value_ms_), kOldestMs);
}

void Freshness::update(std::uint32_t now_ms) {
    is_oldest_ = age_ms(now_ms) == kOldestMs;
    if (state_ == State::NotStarted) {
        since_ms_ = now_ms;
        state_ = State::Waiting;
        return;
    }
    // A value is good up to and including its limit, the wait for the first one ends at the limit (spec 01, 4.2). One
    // that is sent to the unit has a later time than this pass, which began before it came.
    const std::uint32_t silent_ms = stamp_age_ms(now_ms, since_ms_);
    if (silent_ms > limit_ms_ || (state_ == State::Waiting && silent_ms == limit_ms_)) {
        state_ = State::Expired;
    }
}

}  // namespace ot3::control
