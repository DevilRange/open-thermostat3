#pragma once

#include <cstdint>

#include "ot3/hybrid_math.h"

namespace ot3::hybrid {

struct CondensingInput {
    std::uint32_t now_ms;
    float demand_c;
    float error_k;
    float return_mean_c;
    float return_target_c;
};

/// Lowers the flow setpoint slowly while the return is too warm for condensing (spec 04, 4.12).
class CondensingGuard {
public:
    /// The highest flow setpoint, NaN for no limit.
    [[nodiscard]] float limit(const CondensingInput& input);

private:
    [[nodiscard]] bool next_step_due(std::uint32_t now_ms);

    float limit_c_ = kNoValue;
    std::uint32_t last_step_ms_ = 0;
};

}  // namespace ot3::hybrid
