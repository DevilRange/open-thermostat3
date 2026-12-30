#include "ot3/cooling.h"

#include <algorithm>
#include <cmath>

#include "ot3/elapsed.h"

namespace ot3::control {

namespace {

// Spec 01, 4.10.
constexpr float kStartAboveTargetK = 0.3F;
constexpr float kStopBelowTargetK = -0.2F;
constexpr std::uint32_t kMinimumOffMs = 300'000;
constexpr std::uint32_t kMinimumOnMs = 180'000;

std::uint8_t level_for(float above_target_k) {
    constexpr float kSharePerKelvin = 0.5F;
    constexpr float kPercent = 100.0F;
    constexpr float kLowestPercent = 20.0F;
    const float percent = std::round(above_target_k * kSharePerKelvin * kPercent);
    // fmax also turns a value that is not a number into the lowest level
    return static_cast<std::uint8_t>(std::fmin(std::fmax(percent, kLowestPercent), kPercent));
}

}  // namespace

void Cooling::step(std::uint32_t now_ms, bool possible, float room_c, float target_c) {
    const float above_target_k = room_c - target_c;
    if (!possible) {
        if (called_) {
            change(false, now_ms);
        }
    } else if (!called_) {
        const bool rested = changed_ms_ == 0 || has_elapsed(now_ms, changed_ms_, kMinimumOffMs);
        if (above_target_k >= kStartAboveTargetK && rested) {
            change(true, now_ms);
        }
    } else if (above_target_k <= kStopBelowTargetK && has_elapsed(now_ms, changed_ms_, kMinimumOnMs)) {
        change(false, now_ms);
    }
    level_percent_ = called_ ? level_for(above_target_k) : std::uint8_t{0};
}

void Cooling::change(bool to_called, std::uint32_t now_ms) {
    called_ = to_called;
    changed_ms_ = now_ms;
}

}  // namespace ot3::control
