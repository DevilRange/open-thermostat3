#pragma once

#include <cstdint>

#include "scenario.h"
#include "thermostat_port.h"

namespace ot3::sim {

/// The people: turn the dial, use a schedule and holds. Takes the place of the thermostat's own schedule and hold
/// (spec 03b) until core/ has them, so it uses the thermostat's clock, right or wrong.
class Household {
public:
    /// The event has just been applied to the knobs.
    void take(const Event& event, const Knobs& knobs);
    /// The room setpoint that is valid now.
    [[nodiscard]] double setpoint(std::int64_t now_ms, const WallClock& clock, const Knobs& knobs);

private:
    double setpoint_c_ = 21.0;
    double last_point_c_ = 0.0;
    int program_ = 0;
    std::int64_t hold_until_ms_ = 0;
};

}  // namespace ot3::sim
