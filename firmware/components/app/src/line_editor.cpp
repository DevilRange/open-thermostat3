#include "line_editor.h"

#include <span>
#include <utility>

namespace ot3::app {

LineEditor::Step LineEditor::take(char character) {
    constexpr char kBackspace = '\b';
    constexpr char kDelete = '\x7F';
    if (std::exchange(has_ended_, false)) {
        size_ = 0;
    }
    if (character == '\r' || character == '\n') {
        const bool was_too_long = std::exchange(is_too_long_, false);
        has_ended_ = true;
        if (was_too_long) {
            return {.event = Event::TooLong, .echo = "\n"};
        }
        return size_ == 0 ? Step{} : Step{.event = Event::Line, .echo = "\n"};
    }
    if (character == kBackspace || character == kDelete) {
        if (size_ == 0) {
            return {};
        }
        --size_;
        return {.echo = "\b \b"};
    }
    if (character < ' ') {
        return {};
    }
    if (size_ == text_.size()) {
        is_too_long_ = true;
        return {};
    }
    const std::span places(text_);
    places[size_] = character;
    ++size_;
    last_ = character;
    return {.echo = {&last_, 1}};
}

}  // namespace ot3::app
