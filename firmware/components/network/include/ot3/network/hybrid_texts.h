#pragma once

#include <cstddef>
#include <span>
#include <string_view>

#include "ot3/hybrid_result.h"
#include "ot3/ot_capability.h"

/// Two texts of Hybrid that the page, the log and the console show alike (spec 04b, 4.8).
namespace ot3::network {

inline constexpr std::size_t kLongestHybridText = 128;

/// "ff+trim | idle | ff=nan trim=0.00 tset=10.0 dm=0". The text lies in `buffer`.
[[nodiscard]] std::string_view hybrid_state_text(const hybrid::Result& result,
                                                 std::span<char, kLongestHybridText> buffer);

/// What the boiler can do: "28:P 27:S ...". `map`: nothing if it is not known yet.
[[nodiscard]] std::string_view capability_text(const link::CapabilityMap* map,
                                               std::span<char, kLongestHybridText> buffer);

}  // namespace ot3::network
