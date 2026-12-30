#pragma once

#include "ot3/hybrid_inputs.h"

namespace ot3::hybrid {

/// The inputs of one call with what several stages derive from them.
struct Pass {
    Inputs in;
    float dt_s = 0.0F;         ///< since the last call, at most 10 (spec 04, 4.1)
    float error_k = kNoValue;  ///< target - room; positive = too cold
    bool ch_burning = false;   ///< `burnCH`: the flame burns for the heating
    bool new_sensor = false;   ///< another sensor measures the room since less than 5 minutes
};

}  // namespace ot3::hybrid
