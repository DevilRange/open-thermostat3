#pragma once

#include <cstdint>

namespace ot3 {

/// Whole degrees as the original puts them into one byte: cut, not rounded, and only the low byte of the whole number.
/// 255 for NaN and what is too large, 0 for what is too small (spec 02, 4.6, ID 56). The settings must not let
/// impossible values get here.
[[nodiscard]] std::uint8_t whole_degrees(float value_c);

}  // namespace ot3
