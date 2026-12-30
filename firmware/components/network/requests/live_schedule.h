#pragma once

#include <atomic>
#include <cstdint>

#include "ot3/board/flag.h"
#include "ot3/elapsed.h"

namespace ot3::network {

/// When all browsers get the state over the WebSocket: every 5 s, after every change of a setting and when somebody
/// asks for it (spec 03c, 4.7).
class LiveSchedule {
public:
    /// From any task: a browser has connected, or something has changed that is no setting. A request, not a message
    /// of its own: however often it is called, one message follows.
    void ask() { is_asked_.store(true); }

    /// In every pass of the main loop. `revision`: of the settings. True if the state has to be sent now.
    [[nodiscard]] bool is_due(std::uint32_t now_ms, std::uint32_t revision) {
        constexpr std::uint32_t kPeriodMs = 5000;
        const bool is_asked = board::take(is_asked_);
        if (!is_asked && revision == revision_ && elapsed_ms(now_ms, sent_ms_) < kPeriodMs) {
            return false;
        }
        revision_ = revision;
        sent_ms_ = now_ms;
        return true;
    }

private:
    std::atomic<bool> is_asked_ = true;
    std::uint32_t revision_ = 0;
    std::uint32_t sent_ms_ = 0;
};

}  // namespace ot3::network
