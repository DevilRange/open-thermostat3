#pragma once

#include <cstdint>

#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// Hybrid waits after a burn of less than 3 minutes: 5 minutes and until its degree-minutes are at -30, at most 15
/// (spec 04, 4.10, step 8, state 3, and H1). With a low highest setpoint and a boiler that is much too large this
/// comes after every burn, also in a cold room. Worked out from the boiler and the lowest possible demand, not from
/// what the thermostat says about itself.
class ShortBurnPause {
public:
    /// To be called in every tick. True only in the pause after a burn at the highest setpoint that ended because the
    /// water was too warm, and only for as long as the spec lets it last.
    bool update(const Truth& truth, const ThermostatState& state, double lowest_demand_c);

private:
    [[nodiscard]] bool is_over(std::int64_t now_ms) const;

    bool burned_ = false;        // for heating; this and the next: in the last tick
    bool was_too_warm_ = false;  // the water, at the highest setpoint
    std::int64_t burn_from_ms_ = 0;
    std::int64_t pause_from_ms_ = -1;  // -1 = none
    double degree_minutes_ = 0.0;      // the highest that they can be
};

}  // namespace ot3::sim
