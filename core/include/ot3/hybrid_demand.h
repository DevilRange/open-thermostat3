#pragma once

#include <cstdint>

#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_fallback.h"
#include "ot3/hybrid_math.h"
#include "ot3/hybrid_outside.h"
#include "ot3/hybrid_pass.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_time_mark.h"
#include "ot3/hybrid_trim.h"

namespace ot3::hybrid {

/// What the governor did in the call before, as far as the demand has to know.
struct DemandLimits {
    bool hold = false;        ///< the integrals have to stand still
    bool no_request = false;  ///< no heat was requested
    bool held_back = false;   ///< an open window or the heating limit held the demand back
};

/// Flow temperature that the house needs: curve and trim, or the fallback without an outside temperature (spec 04,
/// 4.2 to 4.7). `design_flow_c` is always the flow at the design temperature, learned or set.
class DemandStage {
public:
    explicit DemandStage(const HybridDeviations& deviations)
        : trim_waits_without_request_(deviations.trim_waits_without_request),
          rise_keeps_trim_(deviations.rise_keeps_trim),
          fallback_integral_holds_(deviations.fallback_integral_holds),
          outside_(deviations) {}

    /// New settings: the integrals are brought within their new limits.
    void apply(const Settings& settings);

    void follow_outside(const Pass& pass, const Settings& settings);
    /// To be called in every pass without `follow_outside`.
    void skip(std::uint32_t now_ms) { outside_.skip(now_ms); }
    /// Returns the change of the target in K, 0 if it is too small to count (spec 04, 4.6).
    float follow_target(const Pass& pass, const Settings& settings, float design_flow_c);
    /// Does its work every 10 seconds.
    void step(const Pass& pass, const Settings& settings, float design_flow_c, const DemandLimits& limits);

    [[nodiscard]] float demand_c() const { return demand_c_; }
    [[nodiscard]] float curve_c() const { return curve_c_; }
    [[nodiscard]] float trim_k() const { return trim_k_; }
    [[nodiscard]] const OutsideFilter& outside() const { return outside_; }
    [[nodiscard]] float trim_integral_k() const { return trim_.state().integral_k; }
    /// For a value from outside: one that is not known counts as 0.
    void set_trim_integral(float integral_k, const Settings& settings) {
        trim_.set_integral(known(integral_k) ? integral_k : 0.0F, settings.trim_limit_k);
    }
    /// The target changed by more than 0.5 K in the last 30 minutes.
    [[nodiscard]] bool target_changed_recently(std::uint32_t now_ms) const;

private:
    [[nodiscard]] float curve(const Pass& pass, const Settings& settings, float design_flow_c) const;
    [[nodiscard]] float room_rate(std::uint32_t now_ms, float room_c);
    [[nodiscard]] IntegralMoves trim_moves(const Pass& pass, bool held, const DemandLimits& limits) const;
    void use_curve(const Pass& pass, const Settings& settings, float curve_flow_c, const TrimInput& input);
    void use_fallback(const Pass& pass, const Settings& settings, float dt_s, bool hold);

    bool trim_waits_without_request_;
    bool rise_keeps_trim_;
    bool fallback_integral_holds_;

    OutsideFilter outside_;
    Trim trim_;
    FallbackPi fallback_;

    float last_target_c_ = kNoValue;
    TimeMark target_changed_;
    /// The target was lowered, and the room has not come down to it yet. Not known after a start, so true as well.
    bool after_setback_ = true;

    TimeMark last_step_;
    float demand_c_ = kNoValue;
    float curve_c_ = kNoValue;
    float trim_k_ = 0.0F;
    bool was_on_fallback_ = false;
    bool curve_has_run_ = false;
    float rate_room_c_ = kNoValue;
    TimeMark rate_time_;
};

}  // namespace ot3::hybrid
