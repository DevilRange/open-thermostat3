#pragma once

#include <cstdint>
#include <limits>

#include "thermostat_port.h"
#include "truth.h"

/// Two Hybrids that pulse out of step: what each heats, and which of them heats more in the long run.
namespace ot3::sim {

/// So much may one side be ahead: the longest pause of Hybrid, 20 minutes, and a reserve (spec 04, 4.11).
inline constexpr std::int64_t kMostShiftMs = 25 * kMinuteMs;

/// The time until the burner lights is no part of a pulse, but at most once the length of the pulse: it is taken from
/// the pause that follows (spec 04, 4.11).
class PulsingBurner {
public:
    /// To be called in every tick.
    [[nodiscard]] bool heats(const Truth& truth, const ThermostatState& state);
    [[nodiscard]] double last_flow_c() const { return last_flow_c_; }  ///< NaN before the first burn

private:
    double last_flow_c_ = std::numeric_limits<double>::quiet_NaN();
    bool has_lit_ = false;
    double waited_s_ = 0.0;
};

/// Heating at other times evens out, a fault does not: one side heats longer and longer.
class HeatingBalance {
public:
    /// To be called in every tick. `expected_more` is the part of the time that the left side should heat more than the
    /// right one. True if one side is too far ahead.
    [[nodiscard]] bool update(std::int64_t tick_ms, bool left_heats, bool right_heats, double expected_more);

private:
    double left_more_ms_ = 0.0;  // minus: the right side
};

}  // namespace ot3::sim
