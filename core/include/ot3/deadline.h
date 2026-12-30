#pragma once

#include <bit>
#include <cstdint>

namespace ot3::control {

/// True if `now_ms` is at or after `deadline_ms` by the signed difference, as the original compares. This turns false
/// again 24.9 days after the deadline, so a deadline must be cleared once it has passed. Only code that reproduces a
/// fault of the original keeps it.
[[nodiscard]] constexpr bool deadline_passed(std::uint32_t now_ms, std::uint32_t deadline_ms) {
    return std::bit_cast<std::int32_t>(deadline_ms - now_ms) <= 0;
}

}  // namespace ot3::control
