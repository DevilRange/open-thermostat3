#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace ot3::settings {

/// Keeps a fixed number of texts one behind the other in a fixed piece of memory, so that a single text may be long
/// without reserving that much for each. A new text is first written into the spare memory behind the last one and
/// then taken over; so there must be room for it beside the old one. A view of a text is valid until any text changes.
class TextPool {
public:
    static constexpr std::size_t kTexts = 20;
    /// More than the storage of the original can hold (16 128 bytes in the 20 KB partition, spec 05a), so everything
    /// that is stored there fits.
    static constexpr std::size_t kCapacity = std::size_t{16} * 1024;

    [[nodiscard]] std::string_view get(std::size_t index) const;
    /// The free memory.
    [[nodiscard]] std::span<char> spare();
    /// Replaces a text by the first `length` characters of spare().
    void take_spare(std::size_t index, std::size_t length);

private:
    /// Where the text begins; for kTexts the end of the last one.
    [[nodiscard]] std::size_t start_of(std::size_t index) const;

    std::array<char, kCapacity> characters_{};
    std::array<std::uint16_t, kTexts> lengths_{};
};

}  // namespace ot3::settings
