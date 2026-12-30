#include "ot3/json_number.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>

#include "ot3/number_digits.h"

namespace ot3 {

namespace {

using control::Digits;

constexpr std::uint64_t kFloatDigitsMax = (std::uint64_t{1} << 23U) - 1;  // up to here the library calculates in float
constexpr int kFloatExponentMax = 38;
constexpr int kDoubleExponentMax = 308;
constexpr std::string_view kNoNumber = "null";

// Powers of ten with the exponents 1, 2, 4 ...
constexpr std::array<float, 6> kUp = {1e1F, 1e2F, 1e4F, 1e8F, 1e16F, 1e32F};
constexpr std::array<float, 6> kDown = {1e-1F, 1e-2F, 1e-4F, 1e-8F, 1e-16F, 1e-32F};

/// value * 10^exponent. The order of the multiplications decides the last bit.
template <typename Float, std::size_t kSize>
Float scaled(Float value, int exponent, const std::array<Float, kSize>& up, const std::array<Float, kSize>& down) {
    auto rest = static_cast<unsigned>(std::abs(exponent));
    for (const Float factor : exponent > 0 ? up : down) {
        if ((rest & 1U) != 0) {
            value *= factor;
        }
        rest >>= 1U;
    }
    return value;
}

double magnitude(const NumberDigits& number) {
    if (number.digits == 0 || number.exponent < -kDoubleExponentMax) {
        return 0.0;
    }
    if (number.digits <= kFloatDigitsMax && std::abs(number.exponent) <= kFloatExponentMax) {
        return static_cast<double>(scaled(static_cast<float>(number.digits), number.exponent, kUp, kDown));
    }
    if (number.exponent > kDoubleExponentMax) {
        return std::numeric_limits<double>::infinity();
    }
    return scaled(static_cast<double>(number.digits), number.exponent, kPowersOfTen, kPowersOfTenth);
}

float as_float(double value) {
    constexpr auto kLargest = static_cast<double>(std::numeric_limits<float>::max());
    return value > kLargest ? std::numeric_limits<float>::infinity() : static_cast<float>(value);
}

}  // namespace

std::optional<JsonNumber> read_json_number(std::string_view text) {
    const bool negative = take(text, '-');
    if (!negative) {
        take(text, '+');
    }
    if (!digit_follows(text, kDecimal) && !text.starts_with('.')) {
        return std::nullopt;
    }
    NumberDigits number = take_whole_part(text, kDecimal);
    constexpr auto kLargest = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (text.empty() && number.exponent == 0 && number.digits <= kLargest) {
        const auto size = static_cast<std::int64_t>(number.digits);
        const std::int64_t integer = negative ? -size : size;
        const auto value = static_cast<float>(integer);
        return JsonNumber{.whole = true, .integer = integer, .value = value, .precise = static_cast<double>(value)};
    }
    take_fraction(text, kDecimal, number);
    if (take(text, 'e') || take(text, 'E')) {
        number.exponent += take_exponent(text).value_or(0);
    }
    if (!text.empty()) {
        return std::nullopt;
    }
    const double size = magnitude(number);
    const float value = as_float(size);
    return JsonNumber{.value = negative ? -value : value, .precise = negative ? -size : size};
}

std::string_view write_json_number(float value, control::NumberBuffer& target) {
    return std::isfinite(value) ? write_number(static_cast<double>(value), Digits::Float, target) : kNoNumber;
}

std::string_view write_json_number(const JsonNumber& number, control::NumberBuffer& target) {
    if (!std::isfinite(number.value)) {
        return kNoNumber;
    }
    const bool is_float = number.precise == static_cast<double>(number.value);
    return write_number(number.precise, is_float ? Digits::Float : Digits::Double, target);
}

std::string_view write_exact_json_number(float value, control::NumberBuffer& target) {
    const std::string_view text = write_json_number(value, target);
    if (!std::isfinite(value)) {
        return text;
    }
    const std::optional<JsonNumber> read = read_json_number(text);
    const bool exact = read.has_value() && read->value == value;
    return exact ? text : write_number(static_cast<double>(value), Digits::All, target);
}

}  // namespace ot3
