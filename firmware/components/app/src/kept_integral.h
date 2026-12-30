#pragma once

#include <atomic>
#include <cstdint>

#include "ot3/board/pinned.h"
#include "ot3/integral_store.h"

namespace ot3::app {

/// The copy of the integral in the memory of the real-time clock, which outlives a restart (spec 01, 4.12). The main
/// task starts it once, from then on it belongs to the task `OT`. The place can also hold what another version has left
/// there, because an update restarts by software too.
class KeptIntegral : private board::Pinned {
public:
    /// Throws away what a power-on or a crash has left there.
    void start(control::RestartCause cause);
    [[nodiscard]] bool has_started() const { return has_started_; }

    /// 0, which stands for none, if the place holds nothing of ours.
    [[nodiscard]] static float read();
    static void write(float value);

    /// As it lies in that memory. For the test too.
    struct Memory {
        std::uint32_t value;  ///< the bits of the number; first, because the original has its copy at this address
        std::uint32_t mark;
        std::uint32_t seal;
    };
    [[nodiscard]] static Memory& memory();

private:
    std::atomic<bool> has_started_ = false;
};

}  // namespace ot3::app
