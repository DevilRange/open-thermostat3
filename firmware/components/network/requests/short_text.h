#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "cut.h"

namespace ot3::network {

/// A short text in fixed memory. What does not fit is cut off.
template <std::size_t kLongest>
class ShortText {
public:
    ShortText& add(std::string_view piece) {
        const std::span<char> free = std::span(characters_).subspan(length_);
        const std::string_view fitting = front_of(piece, free.size());
        std::ranges::copy(fitting, free.begin());
        length_ += fitting.size();
        return *this;
    }
    [[nodiscard]] std::string_view view() const { return {characters_.data(), length_}; }

private:
    std::array<char, kLongest> characters_{};
    std::size_t length_ = 0;
};

/// Room for every whole number of 32 bits, or for one with decimals up to 999 999 999.
inline constexpr std::size_t kLongestNumber = 16;
using NumberText = ShortText<kLongestNumber>;

[[nodiscard]] NumberText number_text(std::uint32_t number);

enum class Decimals : std::uint8_t { None, One, Two };
/// Rounded as "%.1f" does it; "nan" for a number that is not known or larger than any measured one.
[[nodiscard]] NumberText number_text(float number, Decimals decimals);

}  // namespace ot3::network
