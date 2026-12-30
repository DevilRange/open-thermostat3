#include "pulses.h"

#include <algorithm>
#include <cmath>

#include "explained.h"

namespace ot3::sim {

bool PulsingBurner::heats(const Truth& truth, const ThermostatState& state) {
    last_flow_c_ = state.heating ? static_cast<double>(state.flow_setpoint_c) : last_flow_c_;
    if (!state.heating || state.hybrid_phase != HybridPhase::Pulses) {
        waited_s_ = 0.0;
        has_lit_ = false;
        return state.heating;
    }
    has_lit_ = has_lit_ || (truth.flame && !truth.hot_water);
    waited_s_ += has_lit_ ? 0.0 : static_cast<double>(truth.tick_ms) / static_cast<double>(kSecondMs);
    return has_lit_ || waited_s_ > pulse_times(truth, state).on_s;
}

bool HeatingBalance::update(std::int64_t tick_ms, bool left_heats, bool right_heats, double expected_more) {
    constexpr double kDrain = 0.1;
    constexpr auto kLimitMs = static_cast<double>(kMostShiftMs);
    const auto tick = static_cast<double>(tick_ms);
    left_more_ms_ -= tick * expected_more;
    if (left_heats != right_heats) {
        left_more_ms_ += left_heats ? tick : -tick;
    } else {
        left_more_ms_ -= std::copysign(std::min(std::abs(left_more_ms_), tick * kDrain), left_more_ms_);
    }
    left_more_ms_ = std::clamp(left_more_ms_, -2.0 * kLimitMs, 2.0 * kLimitMs);
    return std::abs(left_more_ms_) > kLimitMs;
}

}  // namespace ot3::sim
