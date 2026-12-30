// Receive lock.
#include "ot3/stm_rx_lock.h"

#include <doctest/doctest.h>

#include <limits>

namespace ot3::link {
namespace {

constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();

TEST_CASE("receive lock: taken at the first edge, released by the stop byte") {
    ReceiveLock lock(true);
    CHECK(lock.on_falling_edge(1000) == LockAction::Take);
    CHECK(lock.on_falling_edge(1005) == LockAction::None);
    CHECK(lock.on_stop_byte() == LockAction::Release);
    CHECK(lock.on_loop(2000) == LockAction::None);
}

TEST_CASE("receive lock: released after 10 ms, also across the counter wrap") {
    ReceiveLock lock(true);
    CHECK(lock.on_falling_edge(1000) == LockAction::Take);
    CHECK(lock.on_loop(1010) == LockAction::None);
    CHECK(lock.on_loop(1011) == LockAction::Release);
    CHECK(lock.on_falling_edge(kCounterMax - 20) == LockAction::Take);
    CHECK(lock.on_loop(3) == LockAction::Release);
}

}  // namespace
}  // namespace ot3::link
