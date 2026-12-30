#include "noise.h"

namespace ot3::sim {

namespace {

// SplitMix64 (public domain, Sebastiano Vigna): one round spreads every input bit over the whole result.
std::uint64_t mix(std::uint64_t value) {
    value += 0x9E3779B97F4A7C15U;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9U;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBU;
    return value ^ (value >> 31U);
}

}  // namespace

std::uint64_t random_bits(std::uint64_t seed, Stream stream, std::int64_t index) {
    return mix(mix(mix(seed) ^ static_cast<std::uint64_t>(stream)) ^ static_cast<std::uint64_t>(index));
}

double random_unit(std::uint64_t seed, Stream stream, std::int64_t index) {
    constexpr double kTwoPow53 = 9007199254740992.0;
    return static_cast<double>(random_bits(seed, stream, index) >> 11U) / kTwoPow53;
}

double random_error(std::uint64_t seed, Stream stream, std::int64_t index) {
    const std::uint64_t bits = random_bits(seed, stream, index);
    constexpr double kTwoPow32 = 4294967296.0;
    const double first = static_cast<double>(bits >> 32U) / kTwoPow32;
    const double second = static_cast<double>(bits & 0xFFFFFFFFU) / kTwoPow32;
    return first - second;
}

double random_drift(std::uint64_t seed, Stream stream, std::int64_t time_ms, std::int64_t period_ms) {
    const std::int64_t index = time_ms / period_ms;
    const double part = static_cast<double>(time_ms % period_ms) / static_cast<double>(period_ms);
    const double smooth = part * part * (3.0 - 2.0 * part);
    const double from = 2.0 * random_unit(seed, stream, index) - 1.0;
    const double to = 2.0 * random_unit(seed, stream, index + 1) - 1.0;
    return from + (to - from) * smooth;
}

}  // namespace ot3::sim
