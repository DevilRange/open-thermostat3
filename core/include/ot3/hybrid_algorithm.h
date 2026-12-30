#pragma once

#include <cstdint>
#include <optional>

#include "ot3/hybrid_demand.h"
#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_governor.h"
#include "ot3/hybrid_inputs.h"
#include "ot3/hybrid_learner.h"
#include "ot3/hybrid_result.h"
#include "ot3/hybrid_sensor_change.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_statistics.h"
#include "ot3/hybrid_time_mark.h"
#include "ot3/hybrid_window.h"

namespace ot3::hybrid {

/// Values worth keeping over a restart (spec 04b, 4.1). The integral of the trim is kept by the control core (spec 01,
/// 4.12), the preheat rate belongs to the schedule.
struct LearnedValues {
    float design_flow_c = kNoValue;  ///< `learnedFlow`
    float trim_integral_k = 0.0F;    ///< `I`
    float steady_flow_c = kNoValue;  ///< `steadyFlow`
    float lowest_flow_c = kNoValue;  ///< `opv`
    float demand_hours = 0.0F;       ///< `demandHours`
};

/// Learned values that were changed in the settings while the algorithm runs. What is missing has not changed.
struct LearnedChanges {
    std::optional<float> design_flow_c = std::nullopt;
    std::optional<float> steady_flow_c = std::nullopt;
    std::optional<float> lowest_flow_c = std::nullopt;
    std::optional<float> demand_hours = std::nullopt;
};
[[nodiscard]] bool has_any(const LearnedChanges& changes);
/// Both in one; where both have a value, the later one wins.
[[nodiscard]] LearnedChanges joined(const LearnedChanges& earlier, const LearnedChanges& later);

/// The Hybrid heating algorithm (spec 04): gives the flow setpoint from the outside temperature, corrected by the room
/// temperature, and decides when the burner may run. To be called once per control pass, also while heating is off.
class Algorithm {
public:
    /// The firmware uses the default deviations.
    explicit Algorithm(const Settings& settings, const HybridDeviations& deviations = {});

    /// New settings while running: state, timers and learned values stay (spec 04, 4.15).
    void apply(const Settings& settings);

    /// One call. If no time has passed since the last one, nothing changes.
    const Result& step(const Inputs& inputs);
    /// To be called in every control pass without `step`, whatever controls the heating then: a time that has ended
    /// must not come back after weeks (spec 04, H8), and the reach assist ends (4.13).
    void skip(std::uint32_t now_ms) {
        clear_ended_times(now_ms);
        learner_.end_assist();
        demand_.skip(now_ms);
    }
    [[nodiscard]] const Result& result() const { return result_; }
    [[nodiscard]] const Statistics& statistics() const { return statistics_; }

    [[nodiscard]] LearnedValues learned() const;
    /// Takes over what is plausible of the values (spec 04b, 4.1).
    void restore(const LearnedValues& values);
    /// A reset of the settings or a restored backup (B185): each value counts from now on as after a restart with it,
    /// also "nothing learned". The rest stays, and so does the integral of the trim.
    void take_over(const LearnedChanges& changes);
    /// "Reset learned values". The caller also clears what is stored.
    void reset_learned();
    /// To be called when the user has changed the flow at the design temperature: forgets the learned one (spec 04b,
    /// 4.1, "Curve edited by hand").
    void forget_learned_flow();
    /// Limited to the trim limit; NaN counts as 0.
    void set_trim_integral(float integral_k) { demand_.set_trim_integral(integral_k, settings_); }
    /// Flow temperature at minimum output, found by the calibration (spec 04b, 4.4).
    void set_lowest_flow(float flow_c) { governor_.burns().set_lowest_flow(flow_c); }

private:
    [[nodiscard]] float time_step(std::uint32_t now_ms) const;
    void clear_ended_times(std::uint32_t now_ms);

    bool end_times_are_cleared_;
    bool reset_forgets_everything_;
    bool restore_sets_hours_;
    bool learned_values_follow_settings_;

    Settings settings_;
    TimeMark last_call_;
    DemandStage demand_;
    SensorChange sensor_change_;
    WindowDetector window_;
    Governor governor_;
    CurveLearner learner_;
    Statistics statistics_;
    Result result_;
};

}  // namespace ot3::hybrid
