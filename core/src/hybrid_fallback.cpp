#include "ot3/hybrid_fallback.h"

#include <cmath>

#include "ot3/hybrid_math.h"
#include "ot3/hybrid_result.h"

namespace ot3::hybrid {
namespace {

float within_flow_range(float flow_c, const FallbackTuning& tuning) {
    return limited(flow_c, kFlowOffC, tuning.max_flow_c);
}

}  // namespace

FallbackTuning fallback_tuning(const Settings& settings) {
    constexpr float kDefaultKp = 10.0F;
    constexpr float kDefaultKi = 0.003F;
    constexpr float kDefaultMaxC = 80.0F;
    constexpr float kLowestMaxC = 30.0F;
    return {
        settings.fallback_kp > 0.0F ? settings.fallback_kp : kDefaultKp,
        settings.fallback_ki > 0.0F ? settings.fallback_ki : kDefaultKi,
        settings.ch_max_c > kLowestMaxC ? settings.ch_max_c : kDefaultMaxC,
    };
}

float FallbackPi::update(float error_k, float dt_s, const FallbackTuning& tuning) {
    if (!known(error_k)) {
        return kFlowOffC;
    }
    integral_c_ = within_flow_range(std::fma(error_k * tuning.ki, dt_s, integral_c_), tuning);
    return held(error_k, tuning);
}

float FallbackPi::held(float error_k, const FallbackTuning& tuning) const {
    return within_flow_range(std::fma(tuning.kp, error_k, integral_c_), tuning);
}

void FallbackPi::preset(float flow_c, float error_k, const FallbackTuning& tuning) {
    if (known(flow_c)) {
        const float error = known(error_k) ? error_k : 0.0F;
        integral_c_ = within_flow_range(std::fma(-tuning.kp, error, flow_c), tuning);
    }
}

void FallbackPi::apply_limit(const FallbackTuning& tuning) {
    integral_c_ = within_flow_range(integral_c_, tuning);
}

}  // namespace ot3::hybrid
