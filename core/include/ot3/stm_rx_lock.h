#pragma once

#include <cstdint>

#include "ot3/ot_time.h"

namespace ot3::link {

/// What to do with the lock that keeps the ESP32 out of light sleep.
enum class LockAction : std::uint8_t { None, Take, Release };

/// Keeps the ESP32 awake while a frame arrives (spec 02, 4.4 "Light sleep on receive"): from the first falling edge on
/// the receive line until a stop byte, or for a little more than 10 ms.
/// The interrupt of the edge and the receive loop both use it, so each call needs a critical section around it.
class ReceiveLock {
public:
    explicit ReceiveLock(bool wrap_safe_timers) : release_at_(wrap_safe_timers) {}

    [[nodiscard]] LockAction on_falling_edge(std::uint32_t now_ms);

    /// Release without a lock taken before is possible and harmless.
    [[nodiscard]] LockAction on_stop_byte();

    /// Once in every pass of the receive loop.
    [[nodiscard]] LockAction on_loop(std::uint32_t now_ms);

private:
    Deadline release_at_;
};

}  // namespace ot3::link
