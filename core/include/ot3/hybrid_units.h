#pragma once

#include <cstdint>

namespace ot3::hybrid {

inline constexpr std::uint32_t kMsInSecond = 1000;
inline constexpr std::uint32_t kMsInMinute = 60'000;
inline constexpr std::uint32_t kMsInHour = 3'600'000;
inline constexpr float kSecondsPerMinute = 60.0F;
inline constexpr float kSecondsPerHour = 3600.0F;
/// Factor between a share of 0 to 1 and percent.
inline constexpr float kPercent = 100.0F;

}  // namespace ot3::hybrid
