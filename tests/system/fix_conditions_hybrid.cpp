#include <cmath>
#include <limits>

#include "fix_conditions.h"
#include "fix_memory.h"
#include "rules.h"

// The "When" of B70 to B77 and B139. Faults that need a setting or an action that the house does not have (highest
// flow of the emitters, heat pump, calibration, reset, statistics) have the condition `never`.
namespace ot3::sim {

namespace {

constexpr std::int64_t kNextPassesMs = 3 * kSecondMs;

/// Hybrid decides, or would if heating were on.
bool has_hybrid(const Truth& truth) {
    return truth.settings.algorithm == Algorithm::Hybrid && truth.running_ms > 0;
}

}  // namespace

/// Hot water during a burn, and then the pause and the burn hold that follow from it.
Condition hot_water_in_hybrid() {
    return
        [lately = Lately{kNextPassesMs}, follows = false](const Truth& truth, const ThermostatState& original) mutable {
            const bool runs = has_hybrid(truth) && truth.hot_water;
            const bool may_follow =
                original.hybrid_phase == HybridPhase::Waits || original.hybrid_phase == HybridPhase::Holds;
            const bool now = lately.update(truth.now_ms, runs);
            follows = has_hybrid(truth) && (now || (follows && may_follow));
            return follows;
        };
}

/// From three times the shortest pause on: 3 x 300 s with the default settings.
Condition hybrid_waits_long() {
    return [waits = Duration{}, lately = Lately{kNextPassesMs}](const Truth& truth,
                                                                const ThermostatState& original) mutable {
        constexpr std::int64_t kLongestPauseMs = 900 * kSecondMs;
        const bool waiting = has_hybrid(truth) && original.hybrid_phase == HybridPhase::Waits;
        const bool is_long = waits.update(truth.now_ms, waiting) > kLongestPauseMs - kNextPassesMs;
        return lately.update(truth.now_ms, waiting && is_long);
    };
}

Condition burn_held_without_flame() {
    return [lately = Lately{kNextPassesMs}](const Truth& truth, const ThermostatState& original) mutable {
        const bool burns = truth.flame && !truth.hot_water;
        return lately.update(truth.now_ms, has_hybrid(truth) && original.hybrid_phase == HybridPhase::Holds && !burns);
    };
}

/// No heat is requested, whatever the reason, so the original lets the integral of the trim fall.
Condition hybrid_requests_nothing() {
    return [lately = Lately{kNextPassesMs}](const Truth& truth, const ThermostatState& original) mutable {
        const bool rests = original.hybrid_phase == HybridPhase::Rests ||
                           original.hybrid_phase == HybridPhase::Limited || original.window_open ||
                           truth.settings.mode != HeatingMode::Heat;
        return lately.update(truth.now_ms, has_hybrid(truth) && rests);
    };
}

/// The preset of the trim acts in the next 10-second stage.
Condition target_rises_in_hybrid() {
    return [last_c = std::numeric_limits<float>::quiet_NaN(), lately = Lately{15 * kSecondMs}](
               const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr float kPresetK = 1.0F;
        const float target_c = truth.settings.room_setpoint_c;
        const bool rises = target_c - last_c > kPresetK;
        last_c = target_c;
        return lately.update(truth.now_ms, has_hybrid(truth) && rises);
    };
}

/// Without an outside temperature Hybrid works with its fallback controller, whose integral is not shown.
Condition hybrid_on_fallback() {
    return [lately = Lately{15 * kSecondMs}](const Truth& truth, const ThermostatState& original) mutable {
        return lately.update(truth.now_ms, has_hybrid(truth) && std::isnan(original.outside_c));
    };
}

Condition hybrid_sees_window() {
    return [lately = Lately{kNextPassesMs}](const Truth& truth, const ThermostatState& original) mutable {
        return lately.update(truth.now_ms, has_hybrid(truth) && original.window_open);
    };
}

Condition reach_assist_runs() {
    return [lately = Lately{kNextPassesMs}](const Truth& truth, const ThermostatState& original) mutable {
        return lately.update(truth.now_ms, has_hybrid(truth) && original.hybrid.assists);
    };
}

}  // namespace ot3::sim
