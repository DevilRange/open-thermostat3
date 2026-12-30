#pragma once

#include <cstdint>

#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_math.h"
#include "ot3/hybrid_modulation_limit.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

/// What the calibration sees in one control pass.
struct CalibrationInput {
    std::uint32_t now_ms;
    float flow_c;              ///< as received
    float modulation_percent;  ///< as received
    bool flame;
    bool ch_active;
    bool hot_water_active;
    bool link_lost;  ///< no answer for more than 60 s
};

enum class CalibrationStep : std::uint8_t {
    NotRunning,
    Running,
    Finished,      ///< ended without a result
    Found,         ///< `lowest_flow_c` holds the result, for Algorithm::set_lowest_flow
    LimitIgnored,  ///< the boiler does not follow ID 14: the caller sets `id14Ignored`
};

/// Holds the maximum modulation at 0: for the calibration of the lowest boiler power, or while pulsing (spec 04b, 4.4
/// and 4.5). The caller passes its settings in; they get their old values back at the end.
class LowPower {
public:
    /// The firmware uses the default deviations.
    explicit LowPower(const HybridDeviations& deviations = {})
        : new_limit_waits_(deviations.new_limit_waits),
          needs_heating_flame_(deviations.calibration_needs_heating_flame),
          impossible_modulation_is_unknown_(deviations.impossible_modulation_is_unknown),
          respects_cap_(deviations.low_power_respects_cap) {}

    /// False if the calibration cannot start.
    [[nodiscard]] bool start_calibration(const CalibrationInput& input, bool limit_ignored, ModulationLimit& limit);
    /// To be called in each control pass before the algorithm.
    [[nodiscard]] CalibrationStep step_calibration(const CalibrationInput& input, ModulationLimit& limit);
    void cancel_calibration(ModulationLimit& limit);
    [[nodiscard]] bool calibrating() const { return calibrating_; }
    [[nodiscard]] float lowest_flow_c() const { return lowest_flow_c_; }

    /// "Maximum modulation 0" while pulsing. `wanted` has the conditions of spec 04b, 4.5. Returns true while it is
    /// held; the flow setpoint is then the effective CH maximum. Writes the limit in every call, as the original: one
    /// that somebody writes in between is lost. See change_limit().
    bool hold_while_pulsing(bool wanted, ModulationLimit& limit);

    /// The user has stored a new limit. While 0 is held it acts afterwards.
    void change_limit(const ModulationLimit& wanted, ModulationLimit& limit);

    /// The flow setpoint while the calibration runs. The algorithm is not called then, but Algorithm::skip. The limits
    /// of spec 01 follow in the common path.
    [[nodiscard]] float calibration_flow_c(const Settings& settings) const;
    /// The flow setpoint while `hold_while_pulsing` returns true.
    [[nodiscard]] float pulse_flow_c(const Settings& settings) const { return below_cap(settings.ch_max_c, settings); }

private:
    /// Saves the limit the first time only.
    void hold(ModulationLimit& limit);
    void release(ModulationLimit& limit);
    [[nodiscard]] CalibrationStep measure(const CalibrationInput& input);
    [[nodiscard]] bool burns(const CalibrationInput& input) const;
    [[nodiscard]] bool runs_high(const CalibrationInput& input) const;
    [[nodiscard]] float below_cap(float flow_c, const Settings& settings) const;

    bool new_limit_waits_;
    bool needs_heating_flame_;
    bool impossible_modulation_is_unknown_;
    bool respects_cap_;

    ModulationLimit saved_;
    bool held_ = false;
    bool calibrating_ = false;
    std::uint32_t start_ms_ = 0;
    float reference_c_ = 0.0F;
    TimeMark stable_since_;
    TimeMark high_since_;
    float lowest_flow_c_ = kNoValue;
};

}  // namespace ot3::hybrid
