#pragma once

namespace ot3::schedule {

/// Minutes that the room needs per kelvin, as the early start learns them: it gives nothing outside of these
/// (spec 03b, 4.6), so a stored rate outside of them was not learned.
inline constexpr float kLowestRate = 10.0F;
inline constexpr float kHighestRate = 120.0F;

}  // namespace ot3::schedule
