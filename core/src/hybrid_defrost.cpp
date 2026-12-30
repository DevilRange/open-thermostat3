#include "ot3/hybrid_defrost.h"

#include "ot3/elapsed.h"

namespace ot3::hybrid {

void DefrostDetector::watch(std::uint32_t now_ms, float flow_c, bool heating) {
    constexpr std::uint32_t kReferenceMs = 180'000;  // spec 04, 4.10, step 7
    constexpr float kDropK = 5.0F;
    constexpr std::uint32_t kDurationMs = 900'000;

    if (!known(flow_c)) {
        return;
    }
    if (!known(reference_c_) || elapsed_ms(now_ms, reference_ms_) > kReferenceMs) {
        reference_c_ = flow_c;
        reference_ms_ = now_ms;
    }
    if (heating && reference_c_ - flow_c > kDropK) {
        until_.set(now_ms + kDurationMs);
    }
}

}  // namespace ot3::hybrid
