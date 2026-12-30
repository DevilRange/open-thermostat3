#include "ot3/burner_hold_limit.h"

#include <algorithm>
#include <limits>

namespace ot3::control {

namespace {

// F05, "Hard limit".
constexpr std::uint32_t kMinuteMs = 60'000;
constexpr std::uint32_t kMostHeldMs = 60 * kMinuteMs;
constexpr std::uint32_t kMostColdMs = 3 * kMinuteMs;
constexpr std::uint32_t kAsideAfterHeldMs = 10 * kMinuteMs;
constexpr std::uint32_t kAsideAfterColdMs = 60 * kMinuteMs;
constexpr std::uint32_t kDayAsideMs = 24 * 60 * kMinuteMs;
constexpr std::uint32_t kShortGapMs = 2 * kMinuteMs;
constexpr std::uint32_t kLongGapMs = 30 * kMinuteMs;

/// Stops at the highest number instead of starting again from 0.
std::uint32_t sum_of(std::uint32_t span_ms, std::uint32_t more_ms) {
    return span_ms + std::min(more_ms, std::numeric_limits<std::uint32_t>::max() - span_ms);
}

}  // namespace

void HoldLimit::count_down(std::uint32_t step_ms) {
    aside_ms_ -= std::min(aside_ms_, step_ms);
    if (aside_ms_ == 0) {
        aside_ = AsideCase::None;
    }
}

void HoldLimit::begin_day_aside() {
    leave_alone(AsideCase::RoomCoolsTooFast, kDayAsideMs);
}

bool HoldLimit::allows(const Pass& pass) {
    if (!pass.heat_wanted) {
        gap_ms_ = sum_of(gap_ms_, pass.step_ms);
        if (gap_ms_ >= kLongGapMs) {
            held_ms_ = 0;
        }
        return false;
    }
    // Minutes run by the clock through a short gap, but only between two times of holding back.
    const std::uint32_t gap_ms = held_ms_ > 0 && gap_ms_ < kShortGapMs ? gap_ms_ : 0;
    gap_ms_ = 0;
    if (!pass.wants_hold || aside_ != AsideCase::None) {
        held_ms_ = 0;
        cold_ms_ = 0;
        return false;
    }
    held_ms_ = sum_of(held_ms_, sum_of(gap_ms, pass.step_ms));
    cold_ms_ = sum_of(cold_ms_, pass.is_too_cool ? pass.step_ms : 0);
    if (cold_ms_ > kMostColdMs) {
        leave_alone(AsideCase::SafetyLimit, kAsideAfterColdMs);
    } else if (held_ms_ > kMostHeldMs) {
        leave_alone(AsideCase::TimeLimit, kAsideAfterHeldMs);
    }
    return aside_ == AsideCase::None;
}

void HoldLimit::leave_alone(AsideCase why, std::uint32_t duration_ms) {
    aside_ = why;
    aside_ms_ = duration_ms;
    held_ms_ = 0;
    cold_ms_ = 0;
}

std::uint32_t HoldLimit::left_ms() const {
    const std::uint32_t used_ms = sum_of(held_ms_, gap_ms_ < kShortGapMs ? gap_ms_ : 0);
    return used_ms > kMostHeldMs ? 0 : kMostHeldMs - used_ms + 1;  // it acts above the limit, not at it
}

}  // namespace ot3::control
