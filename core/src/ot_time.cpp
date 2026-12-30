#include "ot3/ot_time.h"

#include "ot3/elapsed.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kHalfOfCounter = 1U << 31U;

}  // namespace

bool is_later(std::uint32_t a_ms, std::uint32_t b_ms, bool wrap_safe) {
    if (!wrap_safe) {
        return a_ms > b_ms;
    }
    const std::uint32_t span_ms = elapsed_ms(a_ms, b_ms);
    return span_ms != 0 && span_ms < kHalfOfCounter;
}

void Deadline::set(std::uint32_t now_ms, std::uint32_t delay_ms) {
    at_ms_ = now_ms + delay_ms;
    if (!wrap_safe_ && *at_ms_ == 0) {
        at_ms_.reset();
    }
}

bool Deadline::has_passed(std::uint32_t now_ms) const {
    return at_ms_.has_value() && is_later(now_ms, *at_ms_, wrap_safe_);
}

std::uint32_t LogClock::next(std::uint32_t now_ms) {
    const bool is_new = !last_ms_.has_value() || is_later(now_ms, *last_ms_, wrap_safe_);
    const std::uint32_t stamp_ms = is_new ? now_ms : *last_ms_ + 1;
    last_ms_ = stamp_ms;
    return stamp_ms;
}

}  // namespace ot3::link
