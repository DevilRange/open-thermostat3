#include "ot3/elapsed.h"

namespace ot3 {

std::uint32_t elapsed_ms(std::uint32_t now_ms, std::uint32_t start_ms) {
    return now_ms - start_ms;  // unsigned arithmetic wraps by definition, which cancels the wrap of the counter
}

bool has_elapsed(std::uint32_t now_ms, std::uint32_t start_ms, std::uint32_t duration_ms) {
    return elapsed_ms(now_ms, start_ms) >= duration_ms;
}

std::uint32_t stamp_age_ms(std::uint32_t now_ms, std::uint32_t stamp_ms) {
    const std::uint32_t lead_ms = stamp_ms - now_ms;
    return lead_ms <= kLargestLeadMs ? 0 : elapsed_ms(now_ms, stamp_ms);
}

}  // namespace ot3
