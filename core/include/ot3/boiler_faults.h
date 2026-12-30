#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ot3 {

/// The faults that the boiler tells in its message 5, for Home Assistant, the web page and the screen (spec 03d, 4.3):
/// the names of the bits 0, 2, 3, 4 and 5 with a comma between them. Empty if there is none.
class BoilerFaults {
public:
    explicit BoilerFaults(std::uint8_t flags);
    [[nodiscard]] std::string_view text() const { return {text_.data(), size_}; }

private:
    static constexpr std::size_t kLongest = 90;

    void append(std::string_view part);

    std::array<char, kLongest> text_{};
    std::size_t size_ = 0;
};

}  // namespace ot3
