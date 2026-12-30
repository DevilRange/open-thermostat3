#pragma once

#include "ot3/hybrid_settings.h"

namespace ot3::hybrid {

struct FallbackTuning {
    float kp;
    float ki;          ///< per second
    float max_flow_c;  ///< of the integral and the result
};

/// Usable values from the settings (spec 04, 4.5).
[[nodiscard]] FallbackTuning fallback_tuning(const Settings& settings);

/// Plain PI on the room error, used without an outside temperature (spec 04, 4.5).
class FallbackPi {
public:
    static constexpr float kFirstIntegralC = 30.0F;  // spec 04, 3 `J`

    explicit FallbackPi(float integral_c = kFirstIntegralC) : integral_c_(integral_c) {}

    /// The flow setpoint while the integral stands still.
    [[nodiscard]] float held(float error_k, const FallbackTuning& tuning) const;
    /// The flow setpoint; 10 if the error is NaN.
    [[nodiscard]] float update(float error_k, float dt_s, const FallbackTuning& tuning);
    /// Sets the integral so that the next setpoint is `flow_c`, within the limits. NaN changes nothing.
    void preset(float flow_c, float error_k, const FallbackTuning& tuning);
    void apply_limit(const FallbackTuning& tuning);

    [[nodiscard]] float integral_c() const { return integral_c_; }

private:
    float integral_c_;
};

}  // namespace ot3::hybrid
