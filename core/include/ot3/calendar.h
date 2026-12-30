#pragma once

#include <cstdint>

/// Days as numbers: day 0 is 1970-01-01.
namespace ot3 {

inline constexpr std::int32_t kSecondsPerMinute = 60;
inline constexpr std::int64_t kSecondsPerDay = 86400;
inline constexpr std::int64_t kDaysPerWeek = 7;

/// Remainder that is never negative.
[[nodiscard]] constexpr std::int64_t positive_remainder(std::int64_t value, std::int64_t divisor) {
    return ((value % divisor) + divisor) % divisor;
}

/// The day of a time in seconds since the beginning of day 0.
[[nodiscard]] constexpr std::int64_t day_of(std::int64_t seconds) {
    return (seconds - positive_remainder(seconds, kSecondsPerDay)) / kSecondsPerDay;
}

/// 0 = Sunday.
[[nodiscard]] constexpr std::int64_t weekday_of(std::int64_t day) {
    constexpr std::int64_t kThursday = 4;  // day 0
    return positive_remainder(day + kThursday, kDaysPerWeek);
}

}  // namespace ot3
