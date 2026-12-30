#pragma once

#include <cstdint>

namespace ot3::board {

/// Whether an answer of the boiler is on its way, which the commands of the panel would destroy (decision 23, 3).
class OpenAnswer {
public:
    void asked(std::uint32_t now_ms);
    /// The STM32 has reported; `by_boiler`: with a word of the boiler, not that there was none.
    void answered(bool by_boiler);
    /// Not after 1 s, and not if the question before stayed without an answer: then there is nothing to save.
    [[nodiscard]] bool is_due(std::uint32_t now_ms) const;

private:
    std::uint32_t asked_ms_ = 0;
    bool open_ = false;
    bool without_answer_ = false;  // the last question that is over
    bool silent_before_ = false;   // the same at the time of the open question
};

}  // namespace ot3::board
