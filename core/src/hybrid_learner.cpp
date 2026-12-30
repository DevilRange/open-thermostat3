#include "ot3/hybrid_learner.h"

#include <algorithm>
#include <cmath>

#include "ot3/hybrid_units.h"

namespace ot3::hybrid {
namespace {

/// Upper limit of the learned flow (spec 04, 4.13).
float highest_learned_flow(const Settings& settings) {
    constexpr float kHeatPump = 60.0F;
    constexpr float kBoiler = 85.0F;
    if (settings.appliance == Appliance::HeatPump) {
        return kHeatPump;
    }
    return settings.emitter_cap_c > 0.0F ? settings.emitter_cap_c : kBoiler;
}

/// Limits of the learned flow (spec 04, 4.13).
float within_learning_range(float flow_c, const Settings& settings) {
    constexpr float kHeatPumpLowest = 30.0F;
    constexpr float kCappedLowest = 28.0F;
    constexpr float kLowest = 35.0F;
    float lowest = settings.emitter_cap_c > 0.0F ? kCappedLowest : kLowest;
    if (settings.appliance == Appliance::HeatPump) {
        lowest = kHeatPumpLowest;
    }
    return limited(flow_c, lowest, highest_learned_flow(settings));
}

/// Normal heating, neither pulsing nor a special state.
bool heats_normally(State state) {
    return state == State::Demand || state == State::BurnHold;
}

bool pulses(State state) {
    return state == State::PulseOn || state == State::PulseOff;
}

/// How far the reach assist moves the curve in a time step.
float assist_step(float dt_s) {
    constexpr float kPerMinuteK = 0.1F;  // spec 04, 4.13
    return (dt_s * kPerMinuteK) / kSecondsPerMinute;
}

bool is_night(std::int8_t hour) {
    constexpr std::int8_t kFirstDayHour = 7;  // spec 04, 4.13
    constexpr std::int8_t kLastDayHour = 21;
    return hour >= 0 && (hour < kFirstDayHour || hour > kLastDayHour);
}

}  // namespace

bool CurveLearner::step(const Pass& pass, const Settings& settings, const Decision& decision, float trim_k, bool held) {
    // The trim still answers to the jump of the room value, not to the house.
    const bool waits = waits_after_new_sensor_ && pass.new_sensor;
    if (!waits) {
        sum_up_night(pass, settings, decision, trim_k);
    }
    learn_from_night(pass.in.hour, settings);
    measure_room_rate(pass);
    // With a curve that is far too low the boiler only pulses: the temporary assist has to work there too.
    const bool heats = heats_normally(decision.state) || (assist_is_temporary_ && pulses(decision.state));
    const bool assists = assist_reach(pass, settings, trim_k, heats && !held && !waits);
    lower_assist(pass, settings);
    return assists;
}

void CurveLearner::sum_up_night(const Pass& pass, const Settings& settings, const Decision& decision, float trim_k) {
    constexpr float kSameTargetK = 0.3F;  // spec 04, 4.13
    constexpr std::uint32_t kSettleMs = 10'800'000;
    constexpr float kLargestErrorK = 1.0F;

    if (known(pass.in.target_c)) {
        if (std::fabs(pass.in.target_c - night_target_c_) > kSameTargetK) {
            night_target_changed_.set(pass.in.now_ms);
        }
        night_target_c_ = pass.in.target_c;
    }
    const bool settled =
        !night_target_changed_.is_set() || night_target_changed_.elapsed_ms(pass.in.now_ms) >= kSettleMs;
    if (settings.adapt_curve && is_night(pass.in.hour) && decision.heat && heats_normally(decision.state) && settled &&
        std::fabs(pass.error_k) <= kLargestErrorK) {
        trim_sum_ += static_cast<double>(trim_k) * static_cast<double>(pass.dt_s);
        trim_time_s_ += static_cast<double>(pass.dt_s);
    }
}

void CurveLearner::learn_from_night(std::int8_t hour, const Settings& settings) {
    constexpr std::int8_t kLearningHour = 3;  // spec 04, 4.13
    constexpr double kShortestNightS = 3600.0;
    constexpr float kClearTrimK = 0.7F;
    constexpr float kStepK = 1.0F;

    if (hour < 0) {
        return;
    }
    if (hour == kLearningHour && last_hour_ != kLearningHour) {
        if (settings.adapt_curve && trim_time_s_ >= kShortestNightS) {
            const float mean_trim = static_cast<float>(trim_sum_ / trim_time_s_);
            if (std::fabs(mean_trim) > kClearTrimK) {
                const float change = mean_trim > 0.0F ? kStepK : -kStepK;
                learned_flow_c_ = within_learning_range(base_flow_c(settings) + change, settings);
            }
        }
        trim_sum_ = 0.0;
        trim_time_s_ = 0.0;
    }
    last_hour_ = hour;
}

void CurveLearner::measure_room_rate(const Pass& pass) {
    constexpr std::uint32_t kShortestMs = 300'000;  // spec 04, 4.13
    constexpr std::uint32_t kLongestMs = 600'000;

    const float room = pass.in.room_c;
    if (!known(room)) {
        return;
    }
    const std::uint32_t elapsed = rate_time_.elapsed_ms(pass.in.now_ms);
    if (known(rate_room_c_) && rate_time_.is_set()) {
        if (elapsed < kShortestMs) {
            return;
        }
        rate_k_per_min_ = elapsed > kLongestMs
                              ? kNoValue
                              : (room - rate_room_c_) / (static_cast<float>(elapsed) / static_cast<float>(kMsInMinute));
    }
    rate_room_c_ = room;
    rate_time_.set(pass.in.now_ms);
}

bool CurveLearner::assist_reach(const Pass& pass, const Settings& settings, float trim_k, bool possible) {
    constexpr float kErrorToStartK = 1.2F;  // spec 04, 4.13, also all below
    constexpr float kErrorToStayK = 0.8F;
    constexpr float kNearLimitK = 0.2F;
    constexpr std::uint32_t kPatienceMs = 1'200'000;
    constexpr float kWarmingUp = 0.04F;

    const float smallest_error = out_of_reach_since_.is_set() ? kErrorToStayK : kErrorToStartK;
    if (!possible || !settings.adapt_curve || !(pass.error_k >= smallest_error) ||
        !(trim_k >= settings.trim_limit_k - kNearLimitK)) {
        out_of_reach_since_.clear();
        return false;
    }
    if (!out_of_reach_since_.is_set()) {
        out_of_reach_since_.set(pass.in.now_ms);
    }
    if (out_of_reach_since_.elapsed_ms(pass.in.now_ms) < kPatienceMs || !(rate_k_per_min_ <= kWarmingUp)) {
        return false;
    }
    raise_curve(pass.dt_s, settings);
    return true;
}

void CurveLearner::raise_curve(float dt_s, const Settings& settings) {
    const float base = base_flow_c(settings);
    const float raised = within_learning_range(assist_step(dt_s) + (base + assist_k_), settings);
    if (assist_is_temporary_) {
        assist_k_ = std::max(assist_k_, raised - base);
    } else if (base < raised) {
        learned_flow_c_ = raised;
    }
}

void CurveLearner::lower_assist(const Pass& pass, const Settings& settings) {
    constexpr float kWarmEnoughK = 0.3F;  // spec 04, 4.13, "Ours"
    if (!settings.adapt_curve || !pass.in.heating_enabled) {
        end_assist();
    } else if (pass.error_k < kWarmEnoughK) {
        assist_k_ = std::max(assist_k_ - assist_step(pass.dt_s), 0.0F);
    }
}

float CurveLearner::design_flow_c(const Settings& settings) const {
    const float base = base_flow_c(settings);
    return assist_k_ > 0.0F ? std::min(base + assist_k_, highest_learned_flow(settings)) : base;
}

}  // namespace ot3::hybrid
