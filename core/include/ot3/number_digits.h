#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ot3 {

/// 10^1, 10^2, 10^4 ... 10^256: the product of some of them is any power of ten. All up to 10^22 are exact.
inline constexpr std::array<double, 9> kPowersOfTen = {1e1, 1e2, 1e4, 1e8, 1e16, 1e32, 1e64, 1e128, 1e256};
/// 10^-1, 10^-2, 10^-4 ...
inline constexpr std::array<double, 9> kPowersOfTenth = {1e-1, 1e-2, 1e-4, 1e-8, 1e-16, 1e-32, 1e-64, 1e-128, 1e-256};

inline constexpr unsigned kDecimal = 10;
inline constexpr unsigned kHexadecimal = 16;

/// A number from a text: its digits without the point, to be multiplied with base^exponent.
struct NumberDigits {
    std::uint64_t digits = 0;
    int exponent = 0;
};

// The functions below read from the front of a text and remove what they have read.

/// True if the character stands there.
bool take(std::string_view& text, char expected);
/// Digits up to the first other character. Those that do not fit any more only count in the exponent.
[[nodiscard]] NumberDigits take_whole_part(std::string_view& text, unsigned base);
/// The point and the digits after it, if they are there. The number then has at most 52 bits, further digits are lost:
/// so does the JSON library of the original (ArduinoJson 7, source P45), and a double holds it.
void take_fraction(std::string_view& text, unsigned base, NumberDigits& number);
/// A decimal number with or without sign, behind the "e". Nothing if there is no digit.
[[nodiscard]] std::optional<int> take_exponent(std::string_view& text);
/// True if a digit is next. Removes nothing.
[[nodiscard]] bool digit_follows(std::string_view text, unsigned base);

}  // namespace ot3
