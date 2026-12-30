#pragma once
#include <cstdint>

namespace ot3::screen {

inline constexpr float kHundredthsPerDegree = 100.0F;

enum class Rounding : std::uint8_t { HalfUp, Down };

// How a target can be set, and how a ring shows it.
struct TargetScale {
    float min_c = 0.0F;
    float max_c = 0.0F;
    // Of the ring; above 0. A value on the ring is rounded to a multiple of it.
    float step_c = 1.0F;
    // Of "-" and "+".
    float button_step_c = 1.0F;
    Rounding rounding = Rounding::HalfUp;
    // The ring counts in whole units: 100 per °C for heating, 10 for hot water.
    float ring_units_per_degree = kHundredthsPerDegree;
};

// A value that is no number becomes the lowest one.
[[nodiscard]] float limited(const TargetScale& scale, float value_c);
// To a multiple of the step, exact in 1/100 °C.
[[nodiscard]] float rounded(const TargetScale& scale, float value_c);
// Decimals that every multiple of the step needs: 1 or 2.
[[nodiscard]] int target_decimals(const TargetScale& scale);

[[nodiscard]] std::int16_t to_ring(const TargetScale& scale, float value_c);
[[nodiscard]] float from_ring(const TargetScale& scale, std::int16_t units);

}  // namespace ot3::screen
