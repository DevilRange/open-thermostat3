#include "ot3/hybrid_math.h"

#include <algorithm>
#include <cmath>

namespace ot3::hybrid {

void filter(float& value, float time_constant_s, float input, float dt_s) {
    if (!known(input)) {
        return;
    }
    if (!known(value)) {
        value = input;
        return;
    }
    const float share = std::min(dt_s / time_constant_s, 1.0F);
    value = std::fma(share, input - value, value);
}

}  // namespace ot3::hybrid
