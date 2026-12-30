#include <algorithm>
#include <cmath>
#include <sstream>
#include <tuple>

#include "rules.h"

namespace ot3::sim {

namespace {

bool pid_decides(const Truth& truth) {
    return truth.settings.mode == HeatingMode::Heat && truth.settings.algorithm == Algorithm::Pid;
}

/// What bounds the integral, or decides whether it moves.
bool same_control(const UserSettings& left, const UserSettings& right) {
    const auto values = [](const UserSettings& settings) {
        return std::tuple{settings.mode, settings.algorithm, settings.ch_min_c, settings.ch_max_c,
                          settings.pid_floor_c};
    };
    return values(left) == values(right);
}

}  // namespace

std::string KeptIntegral::check(const Truth& truth, const ThermostatState& state) {
    constexpr std::int64_t kSteadyMs = 10 * kMinuteMs;
    constexpr std::int64_t kRestoredMs = 140 * kSecondMs;  // at the latest 130 s after the start
    constexpr double kReserveK = 1.0;                      // rounding of the copy, and noise of the sensor
    const bool online = truth.input->network && truth.input->clock.valid;
    if (truth.running_ms <= 0) {
        watches_ = watches_ || steady_ms_ > kSteadyMs;
        steady_ms_ = pid_decides_.update(truth.now_ms, false);
        may_move_c_ = kReserveK;
        return "";
    }
    if (!watches_) {
        const bool good = pid_decides(truth) && online && truth.room.good_ms > 0 && !state.room_failed &&
                          !state.link_lost && limits_are_settled(truth);
        steady_ms_ = pid_decides_.update(truth.now_ms, good);
        settings_ = truth.settings;
        before_c_ = static_cast<double>(state.integral_c);
        return "";
    }
    const auto target_c = static_cast<double>(truth.settings.room_setpoint_c);
    const double error_k = truth.room_lately ? std::max(std::abs(target_c - truth.room_lately->lowest_c),
                                                        std::abs(target_c - truth.room_lately->highest_c))
                                             : 0.0;
    may_move_c_ += static_cast<double>(truth.settings.ki) * (error_k + kReserveK) * static_cast<double>(truth.tick_ms) /
                   static_cast<double>(kSecondMs);
    watches_ = same_control(settings_, truth.settings) && truth.running_ms <= kRestoredMs;
    const auto now_c = static_cast<double>(state.integral_c);
    if (truth.running_ms <= kRestoredMs || !same_control(settings_, truth.settings) || !online ||
        std::abs(now_c - before_c_) <= may_move_c_) {
        return "";
    }
    std::ostringstream text;
    text << "integral " << before_c_ << " before the restart, " << now_c << " after it";
    return text.str();
}

}  // namespace ot3::sim
