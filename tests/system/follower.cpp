#include "follower.h"

#include <algorithm>

namespace ot3::sim {

namespace {

constexpr double kReserve = 1.15;  // the speed is computed from the values after the pass

}  // namespace

bool Follower::follows(double value, double lowest_k, double highest_k, std::int64_t tick_ms) {
    constexpr double kForgetsS = 3600.0;
    constexpr double kCatchesUpS = 30.0;  // a step comes every 10 s, and a slow pass delays it
    constexpr double kRoundingK = 1e-4;
    const double ticks = kCatchesUpS / in_seconds(tick_ms);
    const double most_up_k = std::max(highest_k * kReserve * ticks, highest_k_);
    const double most_down_k = std::max(-lowest_k * kReserve * ticks, -lowest_k_);
    last_move_k_ = value - value_.value_or(value);
    const double rounding_k = last_move_k_ == 0.0 ? 0.0 : kRoundingK;
    above_k_ = std::max(above_k_ + last_move_k_ - highest_k_ - highest_k * kReserve - rounding_k, -most_up_k);
    below_k_ = std::max(below_k_ - last_move_k_ + lowest_k_ + lowest_k * kReserve - rounding_k, -most_down_k);
    const double kept = 1.0 - std::min(in_seconds(tick_ms) / kForgetsS, 1.0);
    above_k_ *= above_k_ > 0.0 ? kept : 1.0;
    below_k_ *= below_k_ > 0.0 ? kept : 1.0;
    lowest_k_ = 0.0;
    highest_k_ = 0.0;
    value_ = value;
    return std::max(above_k_, below_k_) <= most_k_;
}

}  // namespace ot3::sim
