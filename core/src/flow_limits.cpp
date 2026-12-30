#include "ot3/flow_limits.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

#include "ot3/whole_degrees.h"

namespace ot3::control {

namespace {

constexpr std::uint8_t kLowestLimit = 10;  // a limit must be above this to count

}  // namespace

void FlowLimits::set_user_limits(float ch_min_c, float ch_max_c) {
    const bool no_minimum = ch_min_c < kIdleFlowC || (deviations_.idle_is_off && std::isnan(ch_min_c));
    ch_min_c_ = no_minimum ? 0.0F : ch_min_c;
    ch_max_ = ch_max_c < kIdleFlowC ? std::int8_t{0} : std::bit_cast<std::int8_t>(whole_degrees(ch_max_c));
    if (deviations_.ch_max_10_is_none && ch_max_ <= kLowestLimit) {
        ch_max_ = 0;
    }
}

std::uint8_t FlowLimits::cap() const {
    const std::uint8_t boiler_cap = std::min(boiler_.max_setpoint_c, boiler_.ch_upper_c);
    return ch_max_ > kLowestLimit && ch_max_ < boiler_cap ? static_cast<std::uint8_t>(ch_max_) : boiler_cap;
}

float FlowLimits::apply(float wanted_c) const {
    if (std::isnan(wanted_c)) {
        return kIdleFlowC;
    }
    const float lowest_c = ch_min_c_ < kIdleFlowC ? kIdleFlowC : ch_min_c_;
    const float flow_c = wanted_c < lowest_c ? lowest_c : wanted_c;
    const float cap_c = cap();
    return cap_c < flow_c ? cap_c : flow_c;
}

float FlowLimits::off_if_idle(float flow_c) const {
    const bool is_off = deviations_.idle_is_off && flow_c <= kIdleFlowC;
    return is_off ? std::numeric_limits<float>::quiet_NaN() : flow_c;
}

PidBounds FlowLimits::pid_bounds() const {
    constexpr float kLeastRangeK = 5.0F;
    const float cap_c = cap();
    const float floor_c = std::min(pid_floor_c_, cap_c - kLeastRangeK);  // stays "not a number"
    const bool has_floor = floor_c > kIdleFlowC;
    return {.lower_c = has_floor ? floor_c : kIdleFlowC, .upper_c = cap_c, .off_at_lower = has_floor};
}

}  // namespace ot3::control
