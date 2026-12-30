#include "ot3/hybrid_trim.h"

#include <algorithm>
#include <cmath>

#include "ot3/hybrid_math.h"

namespace ot3::hybrid {
namespace {

constexpr float kDeadbandK = 0.3F;         // spec 04, 2.2 `deadband`
constexpr float kIntegralTimeS = 6000.0F;  // spec 04, 2.2 `trimTi`
constexpr float kSmallestGain = 1.0F;      // spec 04, 4.4, also all below
constexpr float kLargestGain = 6.0F;
constexpr float kLiftAtBaseGainK = 20.0F;
constexpr float kShareInDeadband = 0.1F;
constexpr float kLargestIntegratedErrorK = 1.5F;
constexpr float kUnwindFactor = 2.5F;

}  // namespace

float Trim::update(const TrimInput& input, const TrimTuning& tuning) {
    const float error = input.error_k;
    if (!known(error)) {
        return limited(state_.integral_k, -tuning.limit_k, tuning.limit_k);
    }
    state_.gain =
        limited(((input.curve_c - input.target_c) * tuning.base_gain) / kLiftAtBaseGainK, kSmallestGain, kLargestGain);
    float proportional = error * state_.gain;
    if (std::fabs(error) <= kDeadbandK) {
        proportional *= kShareInDeadband;
    }
    const bool stops_at_zero = input.moves == IntegralMoves::DownToZero && !(error > 0.0F);
    const bool moves = stops_at_zero ? state_.integral_k > 0.0F : input.moves != IntegralMoves::None;
    if (moves && std::fabs(error) <= kLargestIntegratedErrorK) {
        const bool unwinds = (state_.integral_k < 0.0F && error > 0.0F) || (state_.integral_k > 0.0F && error < 0.0F);
        const float speed = unwinds ? kUnwindFactor : 1.0F;
        const float slope = ((state_.gain / kIntegralTimeS) * speed) * error;
        const float integral = std::fma(input.dt_s, slope, state_.integral_k);
        set_integral(stops_at_zero ? std::max(integral, 0.0F) : integral, tuning.limit_k);
    }
    const float sum = (proportional + state_.integral_k) + rate_part(input, tuning);
    return limited(sum, -tuning.limit_k, tuning.limit_k);
}

float Trim::rate_part(const TrimInput& input, const TrimTuning& tuning) {
    constexpr float kFirstNew = 0.8F;
    constexpr float kFirstOld = 0.2F;
    constexpr float kSecondNew = 0.6F;
    constexpr float kSecondOld = 0.4F;
    if (!(tuning.rate_gain > 0.0F) || std::fabs(input.error_k) <= kDeadbandK || !known(input.room_rate_k_per_s)) {
        return 0.0F;
    }
    state_.rate_first = std::fma(input.room_rate_k_per_s, kFirstNew, state_.rate_first * kFirstOld);
    state_.rate_second = std::fma(state_.rate_first, kSecondNew, state_.rate_second * kSecondOld);
    return -tuning.rate_gain * state_.rate_second;
}

void Trim::preset(float trim_k, float error_k, float limit_k) {
    set_integral(std::fma(-state_.gain, known(error_k) ? error_k : 0.0F, trim_k), limit_k);
    state_.rate_first = 0.0F;
    state_.rate_second = 0.0F;
}

void Trim::set_integral(float integral_k, float limit_k) {
    state_.integral_k = limited(integral_k, -limit_k, limit_k);
}

}  // namespace ot3::hybrid
