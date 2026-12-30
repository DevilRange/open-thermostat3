#pragma once

#include <cstdint>

namespace ot3::sim {

/// Every use of chance has its own stream, so one use never shifts the numbers of another.
enum class Stream : std::uint64_t {
    Weather = 1,
    Clouds,
    Builtin,
    External,
    PushedRoom,
    Ble,
    PushedOutside,
    WeatherService,
    AnswerTime,
    LineNoise,
    Generator,
    Moments,
};

/// Chance without a state: the number depends only on seed, stream and index (usually a time). So two runs that differ
/// in one event see the same weather and the same sensor noise, and a shortened run still fails in the same way.
[[nodiscard]] std::uint64_t random_bits(std::uint64_t seed, Stream stream, std::int64_t index);

/// Evenly distributed from 0 to below 1.
[[nodiscard]] double random_unit(std::uint64_t seed, Stream stream, std::int64_t index);

/// From -1 to 1, small values more often than large ones.
[[nodiscard]] double random_error(std::uint64_t seed, Stream stream, std::int64_t index);

/// From -1 to 1, changes slowly: a new random value every `period_ms` with a smooth way between them.
[[nodiscard]] double random_drift(std::uint64_t seed, Stream stream, std::int64_t time_ms, std::int64_t period_ms);

}  // namespace ot3::sim
