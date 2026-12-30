#pragma once

#include "ot3/control_settings.h"

namespace ot3::control {

struct PidBounds {
    static constexpr float kStartUpperC = 80.0F;  // spec 01, section 3

    float lower_c = kIdleFlowC;
    float upper_c = kStartUpperC;
    /// With a PID floor (F10): at or below the lower bound the result is "no heating" instead of the bound.
    bool off_at_lower = false;
};

/// The PI controller of spec 01, 4.5. It has no time step: the integral gain is per pass.
class Pid {
public:
    void set_gains(const PidGains& gains) { gains_ = gains; }
    /// Limits the integral to the new bounds at once.
    void set_bounds(const PidBounds& new_bounds);
    void set_integral(float integral_c);

    /// One pass: adds a step to the integral and returns the flow setpoint. An unknown temperature leaves the integral
    /// alone.
    [[nodiscard]] float step(float target_c, float room_c);

    [[nodiscard]] float integral() const { return integral_c_; }
    [[nodiscard]] const PidBounds& bounds() const { return bounds_; }

private:
    [[nodiscard]] float limited(float integral_c) const;

    static constexpr float kStartIntegralC = 30.0F;  // spec 01, section 3

    PidGains gains_;
    PidBounds bounds_;
    float integral_c_ = kStartIntegralC;
};

}  // namespace ot3::control
