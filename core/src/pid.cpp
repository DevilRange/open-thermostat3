#include "ot3/pid.h"

#include <cmath>

namespace ot3::control {

void Pid::set_bounds(const PidBounds& new_bounds) {
    bounds_ = new_bounds;
    integral_c_ = limited(integral_c_);
}

void Pid::set_integral(float integral_c) {
    integral_c_ = limited(integral_c);
}

float Pid::step(float target_c, float room_c) {
    const float lowest_c = bounds_.off_at_lower ? kIdleFlowC : bounds_.lower_c;
    const float error_k = target_c - room_c;
    if (std::isnan(error_k)) {
        return lowest_c;
    }
    integral_c_ = limited(std::fma(gains_.ki, error_k, integral_c_));
    const float wanted_c = std::fma(gains_.kp, error_k, integral_c_);
    // Before the result is limited to the upper bound, so that a cold room is heated wherever the two bounds are.
    // Written with "not above" so that a result that is not a number does not heat either.
    const bool at_lower = bounds_.off_at_lower ? !(wanted_c > bounds_.lower_c) : wanted_c < bounds_.lower_c;
    if (at_lower) {
        return lowest_c;
    }
    return bounds_.upper_c < wanted_c ? bounds_.upper_c : wanted_c;
}

float Pid::limited(float integral_c) const {
    if (bounds_.upper_c < integral_c) {
        return bounds_.upper_c;
    }
    return integral_c < bounds_.lower_c ? bounds_.lower_c : integral_c;
}

}  // namespace ot3::control
