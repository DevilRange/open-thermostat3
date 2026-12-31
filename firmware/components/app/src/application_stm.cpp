// The part of the main loop that talks to the STM32: its answers, its status, and the pulse if it seems to hang.
#include <array>
#include <cstddef>
#include <cstdint>

#include "application.h"
#include "ot3/stm_frame.h"

namespace ot3::app {

/// Once after our start, as the original, and once after every start of the STM32's program. Not more often: what the
/// request does to a word that is on the line to the boiler at that moment is not known (F15).
void Application::ask_stm_for_status() {
    const std::uint32_t starts = stm_.program_starts();
    if (stm_asked_at_start_ != starts && stm_.send(link::encode_status_request().bytes())) {
        stm_asked_at_start_ = starts;
        unit_.note_chip_asked();
    }
}

void Application::serve_stm(std::uint32_t now_ms) {
    ask_stm_for_status();
    constexpr std::size_t kMostBytesAtOnce = 64;
    std::array<std::uint8_t, kMostBytesAtOnce> buffer{};
    for (auto bytes = stm_.receive(buffer); !bytes.empty(); bytes = stm_.receive(buffer)) {
        for (const std::uint8_t byte : bytes) {
            if (const auto answer = room_.take_byte(now_ms, byte)) {
                boiler_.hand_over(now_ms, *answer);
                chip_restart_.on_answer(*answer);
            }
        }
    }
}

/// Only with a switch on: a pulse for an STM32 that seems to hang.
// EMPTY("The second chip, which talks to the boiler"): nobody is told about a pulse. That is needed before a
// switch goes on.
void Application::watch_stm(std::uint32_t now_ms) {
    if (!chip_restart_.is_on()) {
        return;
    }
    const auto words_sent = static_cast<std::uint32_t>(boiler_part_.state().statistics.sent);
    chip_restart_.pass({.now_ms = now_ms, .words_sent = words_sent, .updating = update_.is_busy()}, stm_);
}

}  // namespace ot3::app
