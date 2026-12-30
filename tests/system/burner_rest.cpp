#include "burner_rest.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "flow_bounds.h"
#include "follower.h"

namespace ot3::sim {

namespace {

struct RestLevel {
    std::int64_t rest_ms = 0;  // R
    double margin_k = 0.0;     // M
};
constexpr std::array<RestLevel, 3> kLevels{{{.rest_ms = 20 * kMinuteMs, .margin_k = 1.0},
                                            {.rest_ms = 25 * kMinuteMs, .margin_k = 2.0},
                                            {.rest_ms = 40 * kMinuteMs, .margin_k = 3.0}}};

/// F05, "It steps aside", as far as it can happen here.
bool may_act(const Truth& truth, const ThermostatState& state) {
    const UserSettings& settings = truth.settings;
    return settings.burner_protection >= 1 && settings.burner_protection <= kLevels.size() &&
           settings.mode == HeatingMode::Heat && settings.algorithm != Algorithm::Hybrid && !state.room_failed &&
           !state.link_lost;
}

/// `e` of F05: with curve and constant temperature from the switching points of a user who has moved them up.
double too_cool_k(const Truth& truth, const ThermostatState& state) {
    constexpr double kUsualPointK = 0.15;
    const UserSettings& settings = truth.settings;
    const double moved_k = std::max({0.0, static_cast<double>(settings.band_bottom_k) + kUsualPointK,
                                     static_cast<double>(settings.band_top_k) - kUsualPointK});
    return error_of(truth, state) + (settings.algorithm == Algorithm::Pid ? 0.0 : moved_k);
}

/// F05, rule 6: the PID does not ask for the largest margin yet.
bool is_below_margin(const Truth& truth, const ThermostatState& state, double margin_k) {
    constexpr double kToleranceK = 0.5;
    if (truth.settings.algorithm != Algorithm::Pid) {
        return false;
    }
    const double wanted_c =
        static_cast<double>(state.integral_c) + static_cast<double>(truth.settings.kp) * error_of(truth, state);
    const double floor_c = pid_floor(truth, truth.highest_flow_c);
    return wanted_c < floor_c + std::min(margin_k, (truth.highest_flow_c - floor_c) / 2.0) + kToleranceK;
}

}  // namespace

/// F05, the hard limit.
void BurnerRest::count_time(const Truth& truth, const ThermostatState& state) {
    constexpr std::int64_t kShortGapMs = 2 * kMinuteMs;
    constexpr std::int64_t kForgottenMs = 30 * kMinuteMs;
    if (state.held_back) {
        held_ms_ += truth.tick_ms + (gap_ms_ < kShortGapMs ? gap_ms_ : 0);
        gap_ms_ = 0;
        return;
    }
    gap_ms_ += truth.tick_ms;
    if (state.heating || gap_ms_ >= kForgottenMs) {
        held_ms_ = 0;
        gap_ms_ = 0;
    }
}

bool BurnerRest::update(const Truth& truth, const ThermostatState& state) {
    constexpr double kComfortLimitK = 0.15;
    constexpr double kRoundingK = 0.001;
    constexpr std::int64_t kLongestMs = 60 * kMinuteMs + 2 * kSecondMs;  // one pass more
    constexpr std::int64_t kToldLateMs = 30 * kSecondMs;  // the thermostat hears of the flame's end some seconds later
    if (truth.flame && !truth.hot_water) {
        flame_ms_ = truth.now_ms;
    }
    count_time(truth, state);
    if (!state.held_back || !may_act(truth, state) || state.heating ||
        static_cast<double>(state.flow_setpoint_c) > kIdleFlowC || held_ms_ > kLongestMs ||
        !(too_cool_k(truth, state) < kComfortLimitK + kRoundingK)) {
        return false;
    }
    const RestLevel& level = kLevels.at(truth.settings.burner_protection - 1U);
    return truth.now_ms - flame_ms_ <= level.rest_ms + kToldLateMs || is_below_margin(truth, state, level.margin_k);
}

}  // namespace ot3::sim
