#include "burner_memory.h"

#include <algorithm>
#include <cmath>

#include "explained.h"

namespace ot3::sim {

namespace {

/// The boiler tells a temperature now and then only. When it answers again after a silence, the last value from before
/// it counts until the next one comes.
void add_told(RecentRange& told_c, const Truth& truth, double now_c) {
    constexpr std::int64_t kSpanMs = kMinuteMs;
    told_c.add(truth.now_ms, now_c);
    if (truth.link_good_ms > kSpanMs) {
        told_c.forget_before(truth.now_ms - kSpanMs);
    }
}

Temperatures widest(const Temperatures& one, const Temperatures& other) {
    return {.lowest_c = std::min(one.lowest_c, other.lowest_c), .highest_c = std::max(one.highest_c, other.highest_c)};
}

}  // namespace

BurnerMemory::BurnerMemory(const HybridMemory& restored) {
    if (!std::isnan(restored.steady_flow_c)) {
        steady_.begin(static_cast<double>(restored.steady_flow_c));
    }
    if (!std::isnan(restored.lowest_flow_c)) {
        lowest_.begin(static_cast<double>(restored.lowest_flow_c));
    }
}

/// The steady water and the water at the lowest power change only while it burns (spec 04, 4.9, step 3).
std::string BurnerMemory::check_burns(const Truth& truth, const ThermostatState& state) {
    constexpr double kSteadyS = 600.0;
    constexpr double kLowestS = 1200.0;
    constexpr double kLowestWaterC = 30.0;
    constexpr double kReadingK = 3.0;  // the value of the boiler is some seconds old
    constexpr double kMostK = 1.5;
    add_told(water_c_, truth, truth.water_c);
    const double coldest_c = water_c_.lowest() - kReadingK;
    const double warmest_c = water_c_.highest() + kReadingK;
    const bool burns = truth.flame && !truth.hot_water;
    const auto check = [&truth, burns](Follower& follower, float claimed_c, double from_c, double to_c, double time_s) {
        const auto value_c = static_cast<double>(claimed_c);
        if (std::isnan(value_c)) {
            follower = Follower{kMostK};
            return true;
        }
        if (!follower.has_begun()) {
            follower.begin(value_c);
            return value_c >= from_c && value_c <= to_c;
        }
        const double share = burns ? in_seconds(truth.tick_ms) / time_s : 0.0;
        return follower.follows(value_c, std::min((from_c - value_c) * share, 0.0),
                                std::max((to_c - value_c) * share, 0.0), truth.tick_ms);
    };
    if (!check(steady_, state.hybrid.steady_flow_c, coldest_c, warmest_c, kSteadyS)) {
        return sentence("steady water ", state.hybrid.steady_flow_c, " after a step of ", steady_.last_move_k(), " K");
    }
    if (!check(lowest_, state.hybrid.lowest_flow_c, kLowestWaterC, warmest_c, kLowestS)) {
        return sentence("water at the lowest power ", state.hybrid.lowest_flow_c, " after a step of ",
                        lowest_.last_move_k(), " K");
    }
    return {};
}

void BurnerMemory::follow_return(const Truth& truth, const ThermostatState& state) {
    constexpr double kMeanS = 300.0;
    add_told(return_now_c_, truth, truth.return_c);
    const Temperatures now{.lowest_c = return_now_c_.lowest(), .highest_c = return_now_c_.highest()};
    if (truth.now_ms - looked_ms_ > truth.tick_ms) {
        // Hybrid runs some seconds before the judge looks, and may have begun its mean in them.
        unseen_return_ = widest(unseen_return_.value_or(now), now);
    }
    looked_ms_ = truth.now_ms;
    if (!truth.flame || truth.hot_water || !state.heating) {
        return;
    }
    const double share = in_seconds(truth.tick_ms) / kMeanS;
    const Temperatures mean = mean_return_.value_or(widest(unseen_return_.value_or(now), now));
    mean_return_ = {.lowest_c = mean.lowest_c + (now.lowest_c - mean.lowest_c) * share,
                    .highest_c = mean.highest_c + (now.highest_c - mean.highest_c) * share};
}

/// At the highest flow setpoint nobody sees that the guard has begun, somewhere above it. It sinks there for as long as
/// it may, and shows itself below that limit only much later.
void BurnerMemory::follow_hidden_guard(const Truth& truth, const ThermostatState& state, bool sinks, double step_k) {
    constexpr double kAtLimitK = 0.05;
    const bool is_hidden = static_cast<double>(state.flow_setpoint_c) >= truth.highest_flow_c - kAtLimitK;
    if (!sinks || !is_hidden || std::isnan(hybrid_curve(truth, state))) {
        return;
    }
    const double demand_c = hybrid_demand(truth, state);
    const Temperatures begins{.lowest_c = demand_c, .highest_c = demand_c};
    hidden_guard_ = widest(hidden_guard_.value_or(begins), begins);
    hidden_guard_->lowest_c -= step_k;
}

bool BurnerMemory::may_come_out_at(double guard_c) const {
    return hidden_guard_ && guard_c >= hidden_guard_->lowest_c - kNearK && guard_c <= hidden_guard_->highest_c + kNearK;
}

/// Begins at the demand, sinks while the return is too warm and the room settled, and rises only when it is colder
/// (spec 04, 4.12).
std::string BurnerMemory::check_guard(const Truth& truth, const ThermostatState& state) {
    constexpr double kReturnC = 52.0;
    constexpr double kReadingK = 0.3;
    constexpr double kSettledK = 0.35;
    constexpr double kClearlySettledK = 0.25;
    constexpr double kMostBelowK = 8.0;
    constexpr std::int64_t kRampMs = 20 * kMinuteMs;  // the flow rises by 1 K a minute
    constexpr double kPerSecondK = 0.5 / 300.0;
    constexpr std::int64_t kBeginsMs = 30 * kMinuteMs;
    constexpr std::int64_t kDemandMs = 12 * kSecondMs;
    follow_return(truth, state);
    const Temperatures mean = mean_return_.value_or(unseen_return_.value_or(Temperatures{}));
    const bool sinks = mean.highest_c > kReturnC - kReadingK && std::abs(error_of(truth, state)) < kSettledK;
    const bool rises = mean.lowest_c < kReturnC - 1.0 + kReadingK;
    const double step_k = kPerSecondK * in_seconds(truth.tick_ms);
    const double demand_c = hybrid_demand(truth, state);
    // Hybrid computes the demand every 10 s (spec 04, 4.7), so the guard may begin at one from before the room was
    // settled.
    if (!std::isnan(demand_c)) {
        demands_c_.add(truth.now_ms, demand_c);
    }
    demands_c_.forget_before(truth.now_ms - kDemandMs);
    if (sinks && !std::isnan(demand_c)) {
        guard_begins_c_.add(truth.now_ms, demands_c_.lowest());
        guard_begins_c_.add(truth.now_ms, demands_c_.highest());
    }
    guard_begins_c_.forget_before(truth.now_ms - kBeginsMs);
    const auto guard_c = static_cast<double>(state.hybrid.guard_c);
    const double lowest_c = demand_c - kMostBelowK;
    const bool too_low = mean.lowest_c > kReturnC + kReadingK && std::abs(error_of(truth, state)) < kClearlySettledK &&
                         guard_c < lowest_c - kNearK;
    if (too_low_.update(truth.now_ms, too_low) > kRampMs) {
        return sentence("condensing guard ", guard_c, ", more than 8 K below the demand of ", demand_c);
    }
    if (std::isnan(guard_c)) {
        guard_.wait(sinks ? -step_k : 0.0, rises ? step_k : 0.0);
        follow_hidden_guard(truth, state, sinks, step_k);
        return {};
    }
    const bool comes_out = may_come_out_at(guard_c);
    hidden_guard_.reset();
    if (guard_.has_begun() && guard_.follows(guard_c, sinks ? -step_k : 0.0, rises ? step_k : 0.0, truth.tick_ms)) {
        return {};
    }
    const bool demand_is_unknown = std::isnan(hybrid_curve(truth, state));
    const bool at_the_lowest = sinks && std::abs(guard_c - lowest_c) < kNearK;
    if (demand_is_unknown || at_the_lowest || comes_out ||
        (!guard_begins_c_.empty() && guard_c >= guard_begins_c_.lowest() - kNearK &&
         guard_c <= guard_begins_c_.highest() + kNearK)) {
        guard_.accept(guard_c);
        return {};
    }
    return sentence("condensing guard ", guard_c, " after a step of ", guard_.last_move_k(), " K, mean return ",
                    mean.lowest_c, " to ", mean.highest_c);
}

std::string BurnerMemory::check(const Truth& truth, const ThermostatState& state) {
    const std::string burns = check_burns(truth, state);
    const std::string guard = check_guard(truth, state);
    return burns.empty() ? guard : burns;
}

}  // namespace ot3::sim
