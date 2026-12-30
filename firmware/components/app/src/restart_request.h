#pragma once

#include <cstdint>
#include <optional>

#include "ot3/board/lock.h"
#include "ot3/board/stm_link.h"
#include "ot3/elapsed.h"

namespace ot3::app {

/// Somebody wants the unit to start again. The main loop does it, when nothing speaks against it any more. Belongs to
/// the main loop: other tasks (web, MQTT, Bluetooth) have to hand their wish to it.
class RestartRequest {
public:
    void ask(std::uint32_t now_ms, std::uint32_t after_ms) {
        asked_ms_ = now_ms;
        after_ms_ = after_ms;
    }
    [[nodiscard]] bool is_due(std::uint32_t now_ms) const {
        return asked_ms_.has_value() && has_elapsed(now_ms, *asked_ms_, after_ms_);
    }
    /// Empty during an update of the STM32, which would stay without a program: try again in the next pass. While the
    /// result is held no update can start.
    static board::Lock::Use keep_updates_away(board::StmLink& stm) { return stm.lines().take_within(0); }

private:
    std::optional<std::uint32_t> asked_ms_;
    std::uint32_t after_ms_ = 0;
};

}  // namespace ot3::app
