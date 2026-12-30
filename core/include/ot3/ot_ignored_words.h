#pragma once

#include <cstdint>
#include <optional>

namespace ot3::link {

/// Finds words that the boiler has heard but does not answer: the STM32 reports a failure for the word, and the words
/// directly before and after it were answered. After any other failure nobody knows whether the boiler has heard it.
class IgnoredWords {
public:
    /// A new word goes out. Not for a word that is sent again.
    void on_new_word(std::uint8_t data_id);

    /// The STM32 has sent the present word and got no good answer. Not when the STM32 itself is silent.
    void on_failure() { present_.has_failed = true; }

    /// An accepted answer. Returns the ID of the word before the present one if the boiler has ignored it.
    [[nodiscard]] std::optional<std::uint8_t> on_answer(std::uint8_t data_id);

private:
    struct Word {
        std::uint8_t data_id = 0;
        bool follows_answer = false;  ///< the word before it was answered
        bool has_failed = false;      ///< at least once
        bool is_answered = false;
    };

    Word before_;
    Word present_;
};

}  // namespace ot3::link
