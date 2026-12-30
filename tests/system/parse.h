#pragma once

#include <charconv>
#include <string_view>
#include <system_error>

namespace ot3::sim {

/// The whole text must be a number.
template <typename Number>
[[nodiscard]] bool parse(std::string_view text, Number& number) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

}  // namespace ot3::sim
