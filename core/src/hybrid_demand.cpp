#include "ot3/hybrid_demand.h"

#include <cmath>

#include "ot3/hybrid_curve.h"
#include "ot3/hybrid_math.h"

namespace ot3::hybrid {
namespace {

TrimTuning trim_tuning(const Settings& settings) {
    constexpr float kRateGain = 0.0F;  // spec 04, 2.2 `trimKd`
    return {settings.trim_limit_k, settings.trim_gain, kRateGain};
}

}  // namespace

void DemandStage::apply(const Settings& settings) {
    trim_.apply_limit(settings.trim_limit_k);
    fallback_.apply_limit(fallback_tuning(settings));
}

void DemandStage::follow_outside(const Pass& pass, const Settings& settings) {
    outside_.update(pass.in.now_ms, pass.in.outside_c, pass.dt_s, settings);
}

float DemandStage::curve(const Pass& pass, const Settings& settings, float design_flow_c) const {
    if (!outside_.valid(pass.in.now_ms)) {
        return kNoValue;
    }
    return flow_curve({pass.in.target_c, outside_.current_c(), design_flow_c, settings.emitter_exponent});
}

float DemandStage::follow_target(const Pass& pass, const Settings& settings, float design_flow_c) {
    constexpr float kSmallestChangeK = 0.5F;  // spec 04, 4.6
    constexpr float kChangeWithoutJumpK = 1.0F;

    const float target = pass.in.target_c;
    if (!known(target)) {
        return 0.0F;
    }
    after_setback_ = after_setback_ && !(pass.error_k >= 0.0F);
    const float change = known(last_target_c_) ? target - last_target_c_ : 0.0F;
    last_target_c_ = target;
    if (!(std::fabs(change) > kSmallestChangeK)) {
        return 0.0F;
    }
    target_changed_.set(pass.in.now_ms);
    after_setback_ = change < 0.0F;
    const bool keeps_trim = rise_keeps_trim_ && change > 0.0F;
    if (std::fabs(change) > kChangeWithoutJumpK && !keeps_trim && curve_has_run_ && known(demand_c_)) {
        const float new_curve = curve(pass, settings, design_flow_c);
        if (known(new_curve)) {
            trim_.preset(demand_c_ - new_curve, pass.error_k, settings.trim_limit_k);
        }
    }
    return change;
}

bool DemandStage::target_changed_recently(std::uint32_t now_ms) const {
    constexpr std::uint32_t kPauseMs = 1'800'000;  // spec 04, 4.6
    return target_changed_.is_set() && target_changed_.elapsed_ms(now_ms) < kPauseMs;
}

void DemandStage::step(const Pass& pass, const Settings& settings, float design_flow_c, const DemandLimits& limits) {
    constexpr std::uint32_t kIntervalMs = 10'000;  // spec 04, 4.7
    constexpr float kFirstStepS = 10.0F;

    const std::uint32_t now = pass.in.now_ms;
    float dt_s = kFirstStepS;
    if (last_step_.is_set()) {
        const std::uint32_t elapsed = last_step_.elapsed_ms(now);
        if (elapsed < kIntervalMs) {
            return;
        }
        dt_s = to_seconds(elapsed);
    }
    last_step_.set(now);

    const float rate = room_rate(now, pass.in.room_c);
    const bool held = limits.hold || pass.in.boiler.hot_water_active || pass.in.sensor_failed ||
                      !known(pass.in.room_c) || target_changed_recently(now);
    const bool on_fallback = !outside_.valid(now);
    if (on_fallback) {
        use_fallback(pass, settings, dt_s, held);
    } else {
        const float curve_flow = curve(pass, settings, design_flow_c);
        const IntegralMoves moves = trim_moves(pass, held, limits);
        use_curve(pass, settings, curve_flow, {pass.error_k, curve_flow, pass.in.target_c, rate, dt_s, moves});
    }
    was_on_fallback_ = on_fallback;
}

IntegralMoves DemandStage::trim_moves(const Pass& pass, bool held, const DemandLimits& limits) const {
    if (held || (trim_waits_without_request_ && !pass.in.heating_enabled)) {
        return IntegralMoves::None;
    }
    // Here a room that is too warm says nothing about the curve. The integral may still rise, so that a cold room can
    // raise the demand until heating starts, and what is above 0 may go: left from a cold morning, it would raise the
    // learned curve every night. Otherwise it falls as in the original, which lowers a curve that is too high (design
    // decision 56).
    const bool stops_at_zero = limits.no_request && (after_setback_ || limits.held_back);
    return trim_waits_without_request_ && stops_at_zero ? IntegralMoves::DownToZero : IntegralMoves::Both;
}

float DemandStage::room_rate(std::uint32_t now_ms, float room_c) {
    // The spec also wants at least 5 s, but here it is never less than the 10 s between two steps.
    constexpr float kLongestS = 60.0F;  // spec 04, 4.7
    if (!known(room_c)) {
        return kNoValue;
    }
    float rate = kNoValue;
    if (known(rate_room_c_) && rate_time_.is_set()) {
        const float elapsed = to_seconds(rate_time_.elapsed_ms(now_ms));
        if (elapsed <= kLongestS) {
            rate = (room_c - rate_room_c_) / elapsed;
        }
    }
    rate_room_c_ = room_c;
    rate_time_.set(now_ms);
    return rate;
}

void DemandStage::use_curve(const Pass& pass, const Settings& settings, float curve_flow_c, const TrimInput& input) {
    curve_c_ = curve_flow_c;
    if (was_on_fallback_ && curve_has_run_ && known(demand_c_) && known(curve_flow_c)) {
        trim_.preset(demand_c_ - curve_flow_c, pass.error_k, settings.trim_limit_k);
    }
    curve_has_run_ = true;
    trim_k_ = trim_.update(input, trim_tuning(settings));
    demand_c_ = trim_k_ + curve_flow_c;
}

void DemandStage::use_fallback(const Pass& pass, const Settings& settings, float dt_s, bool hold) {
    const FallbackTuning tuning = fallback_tuning(settings);
    curve_c_ = kNoValue;
    trim_k_ = 0.0F;
    if (!was_on_fallback_) {
        fallback_.preset(demand_c_, pass.error_k, tuning);
    }
    if (hold && !known(pass.error_k)) {
        demand_c_ = kNoValue;
    } else if (hold && fallback_integral_holds_) {
        demand_c_ = fallback_.held(pass.error_k, tuning);
    } else {
        demand_c_ = fallback_.update(pass.error_k, dt_s, tuning);
    }
}

}  // namespace ot3::hybrid
