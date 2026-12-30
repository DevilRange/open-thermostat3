#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ot3::app {

/// Typed characters become lines, with echo and backspace (specs/05a, section 10).
class LineEditor {
public:
    static constexpr std::size_t kLongestLine = 199;

    enum class Event : std::uint8_t {
        None,
        Line,     ///< text() is complete, until the next take()
        TooLong,  ///< a line that did not fit has ended and is dropped
    };
    struct Step {
        Event event = Event::None;
        std::string_view echo;  ///< to be written, valid until the next take()
    };
    /// CR and LF end a line; an empty one is none.
    [[nodiscard]] Step take(char character);
    /// What has been typed so far.
    [[nodiscard]] std::string_view text() const { return {text_.data(), size_}; }
    /// A line has begun and is not complete.
    [[nodiscard]] bool is_typing() const { return size_ > 0 && !has_ended_; }

private:
    std::array<char, kLongestLine> text_{};
    std::size_t size_ = 0;
    char last_ = 0;
    bool has_ended_ = false;
    bool is_too_long_ = false;
};

}  // namespace ot3::app
