#pragma once

#include <cstdint>

#include "thermostat_port.h"

namespace ot3::sim {

/// Draws the moments at which the tasks of the device read the clock. The pass of the main loop begins with a step. A
/// value gets its time up to one step earlier or later, the boiler's task runs up to half a step earlier or later,
/// before or after the main loop, for ten minutes at the same distance. Now and then a pass takes up to 2.5 s; its time
/// is then so old when it reads the sensors.
class MomentSource {
public:
    explicit MomentSource(std::uint64_t seed) : seed_(seed) {}
    /// `running_ms`: since the start of the thermostat. No moment is before it.
    [[nodiscard]] Moments next(std::int64_t now_ms, std::int64_t tick_ms, std::int64_t running_ms);

private:
    [[nodiscard]] double chance(std::int64_t now_ms, int use) const;
    [[nodiscard]] std::int32_t within(std::int64_t now_ms, int use, std::int64_t limit_ms) const;

    std::uint64_t seed_;
    std::int64_t busy_from_ms_ = 0;
    std::int64_t busy_until_ms_ = 0;
};

}  // namespace ot3::sim
