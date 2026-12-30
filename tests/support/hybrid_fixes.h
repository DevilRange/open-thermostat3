#pragma once

#include <array>
#include <bit>
#include <initializer_list>

#include "ot3/hybrid_deviations.h"

namespace ot3::test {

using HybridFix = bool hybrid::HybridDeviations::*;

/// Every deviation off, also those that are added later: the struct consists of nothing but bools.
inline constexpr auto kHybridOriginal =
    std::bit_cast<hybrid::HybridDeviations>(std::array<bool, sizeof(hybrid::HybridDeviations)>{});

/// The original with only these fixes.
constexpr hybrid::HybridDeviations hybrid_with(std::initializer_list<HybridFix> fixes) {
    hybrid::HybridDeviations deviations = kHybridOriginal;
    for (const HybridFix fix : fixes) {
        deviations.*fix = true;
    }
    return deviations;
}

}  // namespace ot3::test
