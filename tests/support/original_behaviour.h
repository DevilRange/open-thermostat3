#pragma once

#include <array>
#include <bit>

#include "ot3/deviations.h"

namespace ot3::test {

/// Every deviation off, also those that are added later: the struct consists of nothing but bools.
constexpr Deviations as_the_original() {
    return std::bit_cast<Deviations>(std::array<bool, sizeof(Deviations)>{});
}

/// Only this deviation on, for example `only(&Deviations::filter_recovers)`.
constexpr Deviations only(bool Deviations::* deviation) {
    Deviations deviations = as_the_original();
    deviations.*deviation = true;
    return deviations;
}

}  // namespace ot3::test
