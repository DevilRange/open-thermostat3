#pragma once

#include <cstdint>

namespace ot3::board {

/// Milliseconds since the start. Goes back to 0 after 49.7 days; the core expects that.
[[nodiscard]] std::uint32_t now_ms();
/// Whole seconds since the start. Goes on for 136 years.
[[nodiscard]] std::uint32_t uptime_s();

void wait_ms(std::uint32_t milliseconds);

}  // namespace ot3::board
