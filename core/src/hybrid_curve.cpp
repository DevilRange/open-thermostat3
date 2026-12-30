#include "ot3/hybrid_curve.h"

#include <algorithm>
#include <cmath>

#include "ot3/hybrid_math.h"
#include "ot3/hybrid_pow.h"

namespace ot3::hybrid {

float flow_curve(const CurveInput& input) {
    constexpr float kOutsideAtDesign = -10.0F;  // spec 04, 2.2 `outDesign`
    constexpr float kLowestLift = 5.0F;         // spec 04, 4.3, also the next three
    constexpr float kHighestLoad = 1.2F;
    constexpr float kLowestExponent = 0.5F;
    constexpr float kDefaultExponent = 1.25F;

    if (!known(input.target_c)) {
        return kNoValue;
    }
    const float target = input.target_c;
    const float flow_at_design = std::max(input.flow_at_design_c, target + kLowestLift);
    const float design_difference = std::max(target - kOutsideAtDesign, 1.0F);
    const float load = limited((target - input.outside_c) / design_difference, 0.0F, kHighestLoad);
    const float exponent = input.emitter_exponent > kLowestExponent ? input.emitter_exponent : kDefaultExponent;
    return std::fma(flow_at_design - target, curve_power(load, 1.0F / exponent), target);
}

}  // namespace ot3::hybrid
