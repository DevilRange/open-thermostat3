#include "trim_note.h"

#include <cmath>

#include "explained.h"
#include "follower.h"

namespace ot3::sim {

namespace {

/// Hybrid runs also while heating is off, but not in manual mode, and a failed sensor with its own flow setpoint counts
/// as that (spec 01, 4.1 and 4.7).
bool hybrid_runs(const Truth& truth, const ThermostatState& state) {
    const UserSettings& settings = truth.settings;
    const bool manual = settings.mode == HeatingMode::Manual || (state.room_failed && settings.heat_on_sensor_failure);
    return settings.algorithm == Algorithm::Hybrid && !manual && !state.link_lost && !std::isnan(state.room_c);
}

}  // namespace

void TrimNote::update(const Truth& truth, const ThermostatState& state) {
    constexpr float kLoweredK = 0.5F;
    if (truth.running_ms <= 0) {
        *this = TrimNote{waits_};
        return;
    }
    if (!hybrid_runs(truth, state)) {
        return;
    }
    const float target_c = truth.settings.room_setpoint_c;
    const float change_k = target_c_ > 0.0F ? target_c - target_c_ : 0.0F;
    target_c_ = target_c;
    if (std::abs(change_k) > kLoweredK) {
        stands_ = change_k < 0.0F;
    } else if (error_of(truth, state) >= 0.0) {
        stands_ = false;
    }
}

double TrimNote::speed(const Truth& truth, const ThermostatState& state) const {
    const bool waits = waits_ && stands_ && state.hybrid_phase == HybridPhase::Rests;
    const bool is_held = waits && error_of(truth, state) < 0.0 && !(state.hybrid.trim_k > 0.0F);
    return is_held ? 0.0 : trim_speed(truth, state);
}

}  // namespace ot3::sim
