#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ot3 {

/// How many characters the first character of a JSON text takes as written: more than one if it is an escape. 0 at the
/// end and if it is not allowed there: a zero or an escape that is unknown or incomplete.
[[nodiscard]] std::size_t written_length(std::string_view raw);

/// The escape with which a character has to be written in JSON. Empty if it is written as it is, which the original
/// also does with most control characters.
[[nodiscard]] std::string_view escape_of(char character);

/// The characters of a JSON text one by one as UTF-8, escapes resolved. Half a surrogate pair is no error: a first half
/// is dropped, and a second half without a first one gives a character of four bytes, as in the original.
class JsonCharacters {
public:
    /// `raw`: what stands between the quotes, as JsonCursor returns it.
    explicit JsonCharacters(std::string_view raw) : rest_(raw) {}

    /// Nothing at the end.
    [[nodiscard]] std::optional<char> next();

private:
    static constexpr std::size_t kMostFollowing = 3;

    [[nodiscard]] char first_byte(std::uint32_t code_point);

    std::string_view rest_;
    std::array<char, kMostFollowing> waiting_{};  ///< the other bytes of a character that needs more than one
    std::size_t waiting_size_ = 0;
    std::size_t waiting_next_ = 0;
    std::uint32_t first_half_ = 0;  ///< the bits of the last first half of a surrogate pair
};

/// True if the JSON text (what stands between the quotes) reads `plain`.
[[nodiscard]] bool text_equals(std::string_view raw, std::string_view plain);

/// True if both JSON texts read the same.
[[nodiscard]] bool same_text(std::string_view left_raw, std::string_view right_raw);

}  // namespace ot3
