#pragma once

#include <cmath>
#include <limits>

namespace ot3::hybrid {

/// "Not known" in all values of this module (spec 04, 2.1). Every comparison with it is false.
inline constexpr float kNoValue = std::numeric_limits<float>::quiet_NaN();

[[nodiscard]] inline bool known(float value) {
    return !std::isnan(value);
}

/// Spec 04, 2.1 `clamp`. Unlike std::clamp it is defined for `low` > `high`, which unchecked settings can cause, and
/// it passes NaN on.
[[nodiscard]] constexpr float limited(float value, float low, float high) {
    if (value < low) {
        return low;
    }
    return high < value ? high : value;
}

/// Exponential filter, spec 04, 4.0. The first known input becomes the value; an unknown input changes nothing.
void filter(float& value, float time_constant_s, float input, float dt_s);

}  // namespace ot3::hybrid
