#include "ot3/screen/target_scale.h"

#include <algorithm>
#include <cmath>

namespace ot3::screen {
namespace {

constexpr float kTenths = 10.0F;
constexpr float kHalf = 0.5F;

}  // namespace

float limited(const TargetScale& scale, float value_c) {
    // In this order a value that is no number becomes the lowest one, and the lowest one wins if the limits are
    // crossed.
    return std::max(scale.min_c, std::min(value_c, scale.max_c));
}

float rounded(const TargetScale& scale, float value_c) {
    const float steps = value_c / scale.step_c;
    const float whole_steps = std::floor(scale.rounding == Rounding::HalfUp ? steps + kHalf : steps);
    return std::round(whole_steps * scale.step_c * kHundredthsPerDegree) / kHundredthsPerDegree;
}

int target_decimals(const TargetScale& scale) {
    // One decimal is enough if ten steps are a whole number of degrees.
    const float ten_steps = std::round(scale.step_c * kHundredthsPerDegree) / kTenths;
    return ten_steps == std::floor(ten_steps) ? 1 : 2;
}

std::int16_t to_ring(const TargetScale& scale, float value_c) {
    return static_cast<std::int16_t>(std::lround(value_c * scale.ring_units_per_degree));
}

float from_ring(const TargetScale& scale, std::int16_t units) {
    return static_cast<float>(units) / scale.ring_units_per_degree;
}

}  // namespace ot3::screen
