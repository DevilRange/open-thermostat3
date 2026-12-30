#pragma once

#include <cstdint>

namespace ot3::hybrid {

inline constexpr float kFirstTrimGain = 2.0F;  // spec 04, 3 `gain`

struct TrimState {
    float integral_k = 0.0F;
    float gain = kFirstTrimGain;  ///< of the last update
    float rate_first = 0.0F;
    float rate_second = 0.0F;
};

struct TrimTuning {
    float limit_k;    ///< of the integral and the result, both ways
    float base_gain;  ///< `kpBase`
    float rate_gain;  ///< `trimKd`, 0 in the original
};

/// What the integral may do. `DownToZero`: rise, and fall as long as it is above 0.
enum class IntegralMoves : std::uint8_t { Both, DownToZero, None };

struct TrimInput {
    float error_k;
    float curve_c;
    float target_c;
    float room_rate_k_per_s;  ///< NaN = not known
    float dt_s;
    IntegralMoves moves;
};

/// Slow correction of the curve by the room error (spec 04, 4.4).
class Trim {
public:
    Trim() = default;
    explicit Trim(const TrimState& state) : state_(state) {}

    /// The correction in K.
    [[nodiscard]] float update(const TrimInput& input, const TrimTuning& tuning);
    /// Sets the integral so that the next correction is `trim_k`, within the limit.
    void preset(float trim_k, float error_k, float limit_k);
    void set_integral(float integral_k, float limit_k);
    void apply_limit(float limit_k) { set_integral(state_.integral_k, limit_k); }

    [[nodiscard]] const TrimState& state() const { return state_; }

private:
    [[nodiscard]] float rate_part(const TrimInput& input, const TrimTuning& tuning);

    TrimState state_;
};

}  // namespace ot3::hybrid
