#pragma once

#include <cstdint>

#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// Burner protection (docs/features/F05-burner-protection.md) may hold heating back for a while although the room is a
/// little too cool. Worked out from the boiler, the room and a clock of its own; of what the thermostat says about
/// itself only that it is this and nothing else that holds back.
class BurnerRest {
public:
    /// To be called in every tick. True only while it is switched on, gives no heat at all and keeps the limits of F05:
    /// within the longest rest after the last flame, or with the PID below the largest margin; not in a room that has
    /// reached the comfort limit, and not for more than 60 minutes.
    [[nodiscard]] bool update(const Truth& truth, const ThermostatState& state);

private:
    void count_time(const Truth& truth, const ThermostatState& state);

    std::int64_t flame_ms_ = -kForeverMs;  // the last one for the heating
    std::int64_t held_ms_ = 0;             // since heat has passed; short gaps in between count too
    std::int64_t gap_ms_ = 0;              // without a wish for heat, since it was held back last
};

}  // namespace ot3::sim
