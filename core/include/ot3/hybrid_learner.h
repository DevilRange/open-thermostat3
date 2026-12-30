#pragma once

#include <cstdint>

#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_math.h"
#include "ot3/hybrid_pass.h"
#include "ot3/hybrid_result.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

/// Adapts the flow at the design temperature to the house (spec 04, 4.13): one kelvin per night if the trim was needed
/// in one direction. While the trim is at its limit and the room does not get warmer, the reach assist raises the curve
/// slowly: in the original the learned flow, with the fix an addition that goes away again.
class CurveLearner {
public:
    explicit CurveLearner(const HybridDeviations& deviations)
        : assist_is_temporary_(deviations.reach_assist_is_temporary),
          waits_after_new_sensor_(deviations.learning_waits_after_new_sensor) {}

    /// `held`: hot water, a lost sensor, an open window or a recent change of the target disturb the picture.
    /// Returns true while the reach assist raises the curve.
    [[nodiscard]] bool step(const Pass& pass, const Settings& settings, const Decision& decision, float trim_k,
                            bool held);

    /// Flow at the design temperature for the curve: the learned one or the setting, and what the assist adds.
    [[nodiscard]] float design_flow_c(const Settings& settings) const;
    /// NaN = nothing learned.
    [[nodiscard]] float learned_flow_c() const { return learned_flow_c_; }
    void set_learned_flow(float flow_c) { learned_flow_c_ = flow_c; }
    /// Takes back what the assist has added. To be called when Hybrid does not decide and when the learned flow is
    /// forgotten.
    void end_assist() { assist_k_ = 0.0F; }

private:
    /// The learned flow, or the setting.
    [[nodiscard]] float base_flow_c(const Settings& settings) const {
        return known(learned_flow_c_) ? learned_flow_c_ : settings.flow_at_design_c;
    }
    void sum_up_night(const Pass& pass, const Settings& settings, const Decision& decision, float trim_k);
    void learn_from_night(std::int8_t hour, const Settings& settings);
    void measure_room_rate(const Pass& pass);
    void lower_assist(const Pass& pass, const Settings& settings);
    [[nodiscard]] bool assist_reach(const Pass& pass, const Settings& settings, float trim_k, bool possible);
    void raise_curve(float dt_s, const Settings& settings);

    bool assist_is_temporary_;
    bool waits_after_new_sensor_;
    float learned_flow_c_ = kNoValue;
    float assist_k_ = 0.0F;  ///< addition of the assist, never stored

    double trim_sum_ = 0.0;
    double trim_time_s_ = 0.0;
    float night_target_c_ = kNoValue;
    TimeMark night_target_changed_;
    std::int8_t last_hour_ = kHourUnknown;

    TimeMark out_of_reach_since_;
    float rate_room_c_ = kNoValue;
    TimeMark rate_time_;
    float rate_k_per_min_ = kNoValue;
};

}  // namespace ot3::hybrid
