#include "ot3/stm_rx_lock.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kHoldMs = 10;

}  // namespace

LockAction ReceiveLock::on_falling_edge(std::uint32_t now_ms) {
    if (release_at_.is_set()) {
        return LockAction::None;
    }
    release_at_.set(now_ms, kHoldMs);
    return LockAction::Take;
}

LockAction ReceiveLock::on_stop_byte() {
    release_at_.clear();
    return LockAction::Release;
}

LockAction ReceiveLock::on_loop(std::uint32_t now_ms) {
    if (!release_at_.has_passed(now_ms)) {
        return LockAction::None;
    }
    release_at_.clear();
    return LockAction::Release;
}

}  // namespace ot3::link
