#pragma once

#include <cstdint>

#include "scenario.h"

namespace ot3::sim {

struct RandomPlan {
    std::int64_t duration_ms = kDayMs;
    int disturbances_per_day = 12;
    int tick_ms = 100;
};

/// A household chosen by chance (house, boiler, sensors, settings) and what happens to it: people changing settings,
/// showers, windows, lost sensors, a broken line, restarts, clock jumps (decision 0006, point 5). The start is often
/// close to a change of summer time or to the wrap of the millisecond counter.
[[nodiscard]] Scenario random_scenario(std::uint64_t seed, const RandomPlan& plan);

}  // namespace ot3::sim
