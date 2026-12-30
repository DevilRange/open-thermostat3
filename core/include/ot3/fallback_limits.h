#pragma once

#include <cstdint>

/// What happens when a temperature is missing (spec 01, 8.4 and 8.5): all times and substitutes in one place.
/// Reasons: docs/design-decisions.md.
namespace ot3::control::fallback {

inline constexpr std::uint32_t kMinuteMs = 60'000;
inline constexpr std::uint32_t kHourMs = 60 * kMinuteMs;

// Longest age of a value. A source without a good value for longer has failed.
inline constexpr std::uint32_t kWiredSensorLimitMs = 2 * kMinuteMs;  ///< built-in and external sensor
/// Room and outside. The web page promises 15 min; one more, so that a sender with exactly this cycle is never late.
inline constexpr std::uint32_t kPushedLimitMs = 16 * kMinuteMs;
inline constexpr std::uint32_t kPushedLimitOfOriginalMs = 2 * kMinuteMs;
inline constexpr std::uint32_t kDiylessWeatherLimitMs = 20 * kMinuteMs;
inline constexpr std::uint32_t kWeatherServiceLimitMs = 15 * kMinuteMs;

/// A room sensor that had failed is used again after so long with good values (F01).
inline constexpr std::uint32_t kSensorIsBackMs = 5 * kMinuteMs;

/// How long the curve goes on with the last outside temperature.
inline constexpr std::uint32_t kCurveHoldMs = 4 * kHourMs;
/// The outside temperature the curve uses after that.
inline constexpr float kCurveSubstituteC = 0.0F;

}  // namespace ot3::control::fallback
