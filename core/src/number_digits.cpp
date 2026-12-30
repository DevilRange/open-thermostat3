#include "ot3/number_digits.h"

#include <algorithm>
#include <cstddef>
#include <limits>

namespace ot3 {

namespace {

constexpr int kExponentLimit = 10000;  // larger ones are infinite or zero anyway; keeps the counters from overflowing

/// Nothing if the text begins with something else.
std::optional<unsigned> first_digit(std::string_view text, unsigned base) {
    constexpr std::string_view kSmall = "0123456789abcdef";
    constexpr std::string_view kCapital = "0123456789ABCDEF";
    if (text.empty()) {
        return std::nullopt;
    }
    const std::size_t place = std::min(kSmall.find(text.front()), kCapital.find(text.front()));
    return place < base ? std::optional(static_cast<unsigned>(place)) : std::nullopt;
}

std::optional<unsigned> take_digit(std::string_view& text, unsigned base) {
    const std::optional<unsigned> digit = first_digit(text, base);
    text.remove_prefix(digit.has_value() ? 1 : 0);
    return digit;
}

}  // namespace

bool take(std::string_view& text, char expected) {
    const bool found = text.starts_with(expected);
    text.remove_prefix(found ? 1 : 0);
    return found;
}

NumberDigits take_whole_part(std::string_view& text, unsigned base) {
    constexpr std::uint64_t kMost = std::numeric_limits<std::uint64_t>::max();
    NumberDigits number;
    while (const std::optional<unsigned> digit = take_digit(text, base)) {
        if (number.exponent == 0 && number.digits <= (kMost - *digit) / base) {
            number.digits = (number.digits * base) + *digit;
        } else if (number.exponent < kExponentLimit) {
            ++number.exponent;
        }
    }
    return number;
}

void take_fraction(std::string_view& text, unsigned base, NumberDigits& number) {
    constexpr std::uint64_t kMost = (std::uint64_t{1} << 52U) - 1;
    while (number.digits > kMost) {
        number.digits /= base;
        ++number.exponent;
    }
    if (!take(text, '.')) {
        return;
    }
    while (const std::optional<unsigned> digit = take_digit(text, base)) {
        if (number.digits < kMost / base && number.exponent > -kExponentLimit) {
            number.digits = (number.digits * base) + *digit;
            --number.exponent;
        }
    }
}

std::optional<int> take_exponent(std::string_view& text) {
    const bool negative = take(text, '-');
    if (!negative) {
        take(text, '+');
    }
    if (!digit_follows(text, kDecimal)) {
        return std::nullopt;
    }
    int exponent = 0;
    while (const std::optional<unsigned> digit = take_digit(text, kDecimal)) {
        if (exponent < kExponentLimit) {
            exponent = (exponent * static_cast<int>(kDecimal)) + static_cast<int>(*digit);
        }
    }
    return negative ? -exponent : exponent;
}

bool digit_follows(std::string_view text, unsigned base) {
    return first_digit(text, base).has_value();
}

}  // namespace ot3
