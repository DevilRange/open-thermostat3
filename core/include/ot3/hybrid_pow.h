#pragma once

namespace ot3::hybrid {

/// `base` to the power of `exponent`, with the last bit as in the original (spec 04, 2.1); the functions of the usual C
/// libraries differ there. Only for the range of the flow curve: base 0 to 1.2 or NaN, exponent from 0 to below 2.
[[nodiscard]] float curve_power(float base, float exponent);

}  // namespace ot3::hybrid
