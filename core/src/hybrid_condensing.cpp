#include "ot3/hybrid_condensing.h"

#include <algorithm>
#include <cmath>

#include "ot3/elapsed.h"

namespace ot3::hybrid {

float CondensingGuard::limit(const CondensingInput& input) {
    constexpr float kRoomSettledK = 0.3F;  // spec 04, 4.12, also all below
    constexpr float kStepK = 0.5F;
    constexpr float kLargestReductionK = 8.0F;
    constexpr float kReturnHysteresisK = 1.0F;

    if (input.return_target_c < input.return_mean_c && std::fabs(input.error_k) < kRoomSettledK) {
        if (!known(limit_c_)) {
            limit_c_ = input.demand_c;
        }
        if (next_step_due(input.now_ms)) {
            limit_c_ -= kStepK;
        }
        limit_c_ = std::max(limit_c_, input.demand_c - kLargestReductionK);
    } else if (known(limit_c_) && input.return_mean_c < input.return_target_c - kReturnHysteresisK &&
               next_step_due(input.now_ms)) {
        limit_c_ += kStepK;
        if (input.demand_c <= limit_c_) {
            limit_c_ = kNoValue;
        }
    }
    return limit_c_;
}

bool CondensingGuard::next_step_due(std::uint32_t now_ms) {
    constexpr std::uint32_t kStepMs = 300'000;  // spec 04, 4.12
    if (!has_elapsed(now_ms, last_step_ms_, kStepMs)) {
        return false;
    }
    last_step_ms_ = now_ms;
    return true;
}

}  // namespace ot3::hybrid
