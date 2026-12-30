#pragma once

#include <cstdint>

#include "ot3/ot_time.h"

namespace ot3::link {

/// Decides when the next word may go to the STM32 (spec 02, 4.4 "Adapter"): one word at a time, at most 2 s of waiting
/// for the answer, 100 ms of rest after it.
class LinkAdapter {
public:
    explicit LinkAdapter(bool wrap_safe_timers) : deadline_(wrap_safe_timers) {}

    void on_word_sent(std::uint32_t now_ms);

    /// Any answer frame, also one that nobody asked for.
    void on_answer(std::uint32_t now_ms);

    /// Start of each pass. Returns true if the STM32 has not answered in time; the word is given up then.
    [[nodiscard]] bool tick(std::uint32_t now_ms);

    [[nodiscard]] bool is_idle() const { return state_ == State::Idle; }
    [[nodiscard]] bool is_waiting() const { return state_ == State::Waiting; }

private:
    enum class State : std::uint8_t { Idle, Waiting, Pause };

    Deadline deadline_;
    State state_ = State::Idle;
};

}  // namespace ot3::link
