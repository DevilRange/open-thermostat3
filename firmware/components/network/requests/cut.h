#pragma once

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace ot3::network {

// In place of std::string_view::substr(), which brings about 33 KB of exception code into the firmware.

/// At most `length` characters from the front.
[[nodiscard]] constexpr std::string_view front_of(std::string_view text, std::size_t length) {
    text.remove_suffix(text.size() - std::min(length, text.size()));
    return text;
}

/// What is left after `length` characters, or nothing.
[[nodiscard]] constexpr std::string_view rest_after(std::string_view text, std::size_t length) {
    text.remove_prefix(std::min(length, text.size()));
    return text;
}

}  // namespace ot3::network
