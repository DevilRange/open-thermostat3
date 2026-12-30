#include "moments.h"

#include <algorithm>
#include <cmath>

#include "noise.h"
#include "scenario.h"

namespace ot3::sim {

double MomentSource::chance(std::int64_t now_ms, int use) const {
    constexpr std::int64_t kUses = 16;
    return random_unit(seed_, Stream::Moments, now_ms * kUses + use);
}

/// Now and then exactly 0, because equal times are a case of their own.
std::int32_t MomentSource::within(std::int64_t now_ms, int use, std::int64_t limit_ms) const {
    constexpr double kShareOfEqual = 0.2;
    const double position = chance(now_ms, use);
    if (position < kShareOfEqual) {
        return 0;
    }
    const double from_minus_to_plus = 2.0 * (position - kShareOfEqual) / (1.0 - kShareOfEqual) - 1.0;
    return static_cast<std::int32_t>(std::lround(from_minus_to_plus * static_cast<double>(limit_ms)));
}

Moments MomentSource::next(std::int64_t now_ms, std::int64_t tick_ms, std::int64_t running_ms) {
    constexpr double kSlowPassesPerMinute = 0.1;
    constexpr double kLongestPassMs = 2500.0;
    enum Use : int { PushedRoom, PushedOutside, Weather, BoilerTask, BoilerFirst, SlowPass, SlowPassLength };
    Moments moments;
    if (busy_until_ms_ == 0 && chance(now_ms, SlowPass) < kSlowPassesPerMinute * static_cast<double>(tick_ms) /
                                                              static_cast<double>(kMinuteMs)) {
        busy_from_ms_ = now_ms;
        busy_until_ms_ = now_ms + std::lround(chance(now_ms, SlowPassLength) * kLongestPassMs);
    }
    moments.main_loop_is_busy = now_ms < busy_until_ms_;
    if (!moments.main_loop_is_busy && busy_until_ms_ != 0) {
        moments.pass_ms = static_cast<std::int32_t>(busy_from_ms_ - now_ms);
        busy_until_ms_ = 0;
    }
    const std::int64_t step_ms = std::max<std::int64_t>(tick_ms - 1, 0);
    moments.pushed_room_ms = within(now_ms, PushedRoom, step_ms);
    moments.pushed_outside_ms = within(now_ms, PushedOutside, step_ms);
    moments.weather_ms = within(now_ms, Weather, step_ms);
    // Each task runs at its own even pace, so the distance between the two changes only now and then.
    constexpr std::int64_t kSamePhaseMs = 10 * kMinuteMs;
    const std::int64_t phase_ms = now_ms / kSamePhaseMs * kSamePhaseMs;
    moments.boiler_task_ms = within(phase_ms, BoilerTask, step_ms / 2);
    moments.boiler_task_first = chance(phase_ms, BoilerFirst) < 1.0 / 2.0;
    // No task runs before the start. A time before it would look like 49 days after it.
    const auto start_ms = static_cast<std::int32_t>(-std::min<std::int64_t>(running_ms, kHourMs));
    for (std::int32_t* each : {&moments.pass_ms, &moments.pushed_room_ms, &moments.pushed_outside_ms,
                               &moments.weather_ms, &moments.boiler_task_ms}) {
        *each = std::max(*each, start_ms);
    }
    return moments;
}

}  // namespace ot3::sim
