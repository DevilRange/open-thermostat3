#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace ot3::update {

/// A short text in memory of its own. What does not fit is refused as a whole, never cut.
template <std::size_t Capacity>
class FixedText {
public:
    [[nodiscard]] constexpr bool append(std::string_view addition) {
        const bool fits = addition.size() <= Capacity - length_;
        if (fits) {
            for (const char character : addition) {
                characters_.at(length_) = character;
                ++length_;
            }
        }
        return fits;
    }

    [[nodiscard]] constexpr std::string_view view() const { return {characters_.data(), length_}; }

private:
    std::array<char, Capacity> characters_{};
    std::size_t length_ = 0;
};

}  // namespace ot3::update
