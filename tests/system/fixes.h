#pragma once

#include "../support/hybrid_fixes.h"
#include "../support/original_behaviour.h"
#include "ot3/deviations.h"
#include "ot3/hybrid_deviations.h"

namespace ot3::sim {

/// Every switch of the core. All are on in the firmware.
struct Fixes {
    Deviations core;
    hybrid::HybridDeviations hybrid;
};

/// The original, in Hybrid mode too.
inline constexpr Fixes kNoFixes{.core = test::as_the_original(), .hybrid = test::kHybridOriginal};

}  // namespace ot3::sim
