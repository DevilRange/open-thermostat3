#include "ot3/ot_ignored_words.h"

namespace ot3::link {

void IgnoredWords::on_new_word(std::uint8_t data_id) {
    before_ = present_;
    present_ = {.data_id = data_id, .follows_answer = before_.is_answered};
}

std::optional<std::uint8_t> IgnoredWords::on_answer(std::uint8_t data_id) {
    if (data_id != present_.data_id || present_.is_answered) {
        return std::nullopt;
    }
    present_.is_answered = true;
    // If the present word has failed at first, the link has come back only now.
    const bool link_worked = before_.follows_answer && !present_.has_failed;
    const bool is_ignored = link_worked && before_.has_failed && !before_.is_answered;
    return is_ignored ? std::optional(before_.data_id) : std::nullopt;
}

}  // namespace ot3::link
