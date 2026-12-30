#pragma once

#include <cstdint>

#include "ot3/deviations.h"
#include "ot3/pid.h"

namespace ot3::control {

/// Highest flow setpoints that the boiler accepts, in whole degrees. The link refuses impossible ones (spec 02, 4.9).
struct BoilerLimits {
    static constexpr std::uint8_t kBeforeAnswerC = 80;

    std::uint8_t ch_upper_c = kBeforeAnswerC;      ///< ID 49
    std::uint8_t max_setpoint_c = kBeforeAnswerC;  ///< ID 57
};

/// Limits of the flow setpoint from the user and the boiler (spec 01, 4.8).
class FlowLimits {
public:
    explicit FlowLimits(const Deviations& deviations) : deviations_(deviations) {}

    void set_user_limits(float ch_min_c, float ch_max_c);
    /// The user's PID floor (F10). Below 10, or not a number: none.
    void set_pid_floor(float floor_c) { pid_floor_c_ = floor_c; }
    void set_boiler_limits(const BoilerLimits& limits) { boiler_ = limits; }

    /// Highest flow setpoint: the lowest of the user maximum and the two boiler limits, so up to 100.
    [[nodiscard]] std::uint8_t cap() const;
    /// The flow setpoint for a wanted one, lifted to chMin; NaN means "no heating".
    [[nodiscard]] float apply(float wanted_c) const;
    /// For those who say "no heating" with 10 degrees: the PID, Hybrid, a lost link and disabled heating. The original
    /// lifts that to chMin, so heating never ends (K05). A low value of the curve, of constant flow or of the user is
    /// a request to heat and does not come here (spec 01, K05).
    [[nodiscard]] float off_if_idle(float flow_c) const;
    /// The lower one is the PID floor, but far enough below the cap that the PID can still control (F10).
    [[nodiscard]] PidBounds pid_bounds() const;

    [[nodiscard]] float ch_min() const { return ch_min_c_; }
    [[nodiscard]] std::int8_t ch_max() const { return ch_max_; }  ///< for ID 57; 0 or less = none

private:
    Deviations deviations_;
    float ch_min_c_ = 0.0F;
    float pid_floor_c_ = 0.0F;
    std::int8_t ch_max_ = 0;
    BoilerLimits boiler_;
};

}  // namespace ot3::control
