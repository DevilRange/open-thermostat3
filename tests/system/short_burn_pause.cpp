#include "short_burn_pause.h"

#include <algorithm>

namespace ot3::sim {

bool ShortBurnPause::is_over(std::int64_t now_ms) const {
    constexpr std::int64_t kShortestMs = 5 * kMinuteMs;
    constexpr std::int64_t kLongestMs = 3 * kShortestMs;
    constexpr double kReleaseKmin = -30.0;
    constexpr std::int64_t kReserveMs = 20 * kSecondMs;  // it sees the end of the burn in an answer to ID 0
    const std::int64_t waited_ms = now_ms - pause_from_ms_ - kReserveMs;
    return waited_ms > kLongestMs || (waited_ms > kShortestMs && degree_minutes_ <= kReleaseKmin);
}

bool ShortBurnPause::update(const Truth& truth, const ThermostatState& state, double lowest_demand_c) {
    constexpr std::int64_t kShortBurnMs = 3 * kMinuteMs;
    constexpr double kLowestKmin = -200.0;
    constexpr double kHighestKmin = 50.0;
    constexpr double kSameC = 0.02;
    const bool burns = truth.flame && !truth.hot_water;
    if (burns && !burned_) {
        burn_from_ms_ = truth.now_ms;
        pause_from_ms_ = -1;
    }
    if (burned_ && !burns) {
        const bool counts = was_too_warm_ && !truth.hot_water && truth.now_ms - burn_from_ms_ < kShortBurnMs;
        pause_from_ms_ = counts ? truth.now_ms : -1;
        degree_minutes_ = 0.0;
    }
    const auto flow_c = static_cast<double>(state.flow_setpoint_c);
    burned_ = burns;
    was_too_warm_ = burns && state.heating && flow_c >= truth.highest_flow_c - kSameC && truth.water_c > flow_c;
    if (pause_from_ms_ < 0) {
        return false;
    }
    const double minutes = static_cast<double>(truth.tick_ms) / static_cast<double>(kMinuteMs);
    degree_minutes_ =
        std::clamp(degree_minutes_ + (truth.water_c - lowest_demand_c) * minutes, kLowestKmin, kHighestKmin);
    if (is_over(truth.now_ms)) {
        pause_from_ms_ = -1;
        return false;
    }
    return truth.settings.algorithm == Algorithm::Hybrid && state.locked_out && !state.heating;
}

}  // namespace ot3::sim
