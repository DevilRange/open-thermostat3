#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// Numbers as text without std::to_chars and std::from_chars for float and double: their code and tables take 155 and
// 54 KB of flash. For whole numbers they are small.

namespace ot3::control {

/// The text without blanks at both ends.
[[nodiscard]] std::string_view without_blanks(std::string_view text);

/// A number that came in as text (MQTT, REST, stored integral). Blanks around it are allowed; a decimal point, an
/// exponent and hexadecimal digits after 0x too. Everything else gives nothing: empty text, other characters, a decimal
/// comma, "nan", "inf", numbers beyond the float range. The result is the nearest float.
[[nodiscard]] std::optional<float> parse_number(std::string_view text);

/// A whole number in decimal digits, blanks around it allowed. Nothing for any other text or beyond 32 bits.
[[nodiscard]] std::optional<std::uint32_t> parse_unsigned(std::string_view text);

/// Room for the text of any number.
inline constexpr std::size_t kNumberLength = 17;  // -1.234567891e-308
using NumberBuffer = std::array<char, kNumberLength>;

enum class Digits : std::uint8_t {
    Float,   ///< as the JSON library of the original writes a float: 6 decimals, one less for each digit from 10 on
    Double,  ///< as it writes a double: 9 decimals, one less for each digit from 10 on
    All,     ///< 10 digits: enough that no other float is as near. One before the point: 4.509999847e1
};

/// Writes a finite number, without zeros at the end. An exponent follows from 1e7 on and up to 1e-5.
[[nodiscard]] std::string_view write_number(double value, Digits digits, NumberBuffer& target);

/// Writes 1 to 6 decimals, rounded as "%.6f" does. Nothing if it is not a number or beyond +/-1000000.
[[nodiscard]] std::optional<std::string_view> write_fixed(float value, unsigned decimals, NumberBuffer& target);

}  // namespace ot3::control
