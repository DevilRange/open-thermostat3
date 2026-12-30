#include "ot3/hybrid_settings.h"

namespace ot3::hybrid {

float emitter_base(float emitter_cap_c) {
    constexpr float kHighestFloorHeatingCap = 55.0F;
    constexpr float kFloorHeating = 20.0F;
    constexpr float kRadiators = 27.0F;
    return emitter_cap_c > 0.0F && emitter_cap_c <= kHighestFloorHeatingCap ? kFloorHeating : kRadiators;
}

}  // namespace ot3::hybrid
