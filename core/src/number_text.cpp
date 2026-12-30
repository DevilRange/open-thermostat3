#include "ot3/number_text.h"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <span>
#include <system_error>

#include "ot3/number_digits.h"

namespace ot3::control {

namespace {

constexpr double kBase = 10.0;

/// 10^exponent, infinite if a double cannot hold it.
double power_of_ten(unsigned exponent) {
    double power = 1.0;
    for (const double factor : kPowersOfTen) {
        if ((exponent & 1U) != 0) {
            power *= factor;
        }
        exponent >>= 1U;
    }
    return exponent == 0 ? power : std::numeric_limits<double>::infinity();
}

struct ReadNumber {
    NumberDigits number;
    int exponent = 0;  ///< written behind an "e", or a "p" in a hexadecimal number
};

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

/// A number without a sign that fills the whole text.
[[gnu::noinline]] std::optional<ReadNumber> read_digits(std::string_view text, unsigned base) {
    if (!digit_follows(text.substr(text.starts_with('.') ? 1 : 0), base)) {
        return std::nullopt;
    }
    ReadNumber read{.number = take_whole_part(text, base)};
    take_fraction(text, base, read.number);
    const bool hexadecimal = base == kHexadecimal;
    if (take(text, hexadecimal ? 'p' : 'e') || take(text, hexadecimal ? 'P' : 'E')) {
        const std::optional<int> exponent = take_exponent(text);
        if (!exponent.has_value()) {
            return std::nullopt;
        }
        read.exponent = *exponent;
    }
    return text.empty() ? std::optional(read) : std::nullopt;
}

double magnitude(const ReadNumber& read, bool hexadecimal) {
    const auto digits = static_cast<double>(read.number.digits);
    if (hexadecimal) {
        constexpr int kBitsPerDigit = 4;
        return std::ldexp(digits, (read.number.exponent * kBitsPerDigit) + read.exponent);
    }
    // One operation with an exact power, so the result is rounded only once.
    const int exponent = read.number.exponent + read.exponent;
    const double power = power_of_ten(static_cast<unsigned>(std::abs(exponent)));
    return digits == 0.0 || exponent < 0 ? digits / power : digits * power;
}

/// Writes a number from left to right.
class Characters {
public:
    explicit Characters(NumberBuffer& target) : target_(target) {}

    void put(char character) {
        target_[length_] = character;
        ++length_;
    }

    /// Filled up with zeros on the left to at least `least_digits`.
    void put(std::uint32_t number, unsigned least_digits) {
        std::array<char, std::numeric_limits<std::uint32_t>::digits10 + 1> digits{};
        const char* const end = std::to_chars(digits.begin(), digits.end(), number).ptr;
        const std::string_view written(digits.data(), end);
        for (std::size_t length = written.size(); length < least_digits; ++length) {
            put('0');
        }
        for (const char digit : written) {
            put(digit);
        }
    }

    [[nodiscard]] std::string_view view() const { return {target_.data(), length_}; }

private:
    std::span<char> target_;
    std::size_t length_ = 0;
};

/// What stands before and after the point, and the exponent.
struct Parts {
    std::uint32_t whole = 0;
    std::uint32_t fraction = 0;
    unsigned decimals = 0;
    int exponent = 0;
};

/// Brings a value outside the given limits to 1..10 and returns the power of ten that was taken out. The method of the
/// original's library: its steps decide the last digits.
int take_out_power(double& value, double smallest, double largest) {
    const bool large = value >= largest;
    const bool small = value > 0.0 && value <= smallest;
    int exponent = 0;
    for (std::size_t bit = large || small ? kPowersOfTen.size() : 0; bit > 0; --bit) {
        const double up = std::span(kPowersOfTen)[bit - 1];
        const double down = std::span(kPowersOfTenth)[bit - 1];
        const auto step = static_cast<int>(1U << (bit - 1));
        if (large && value >= up) {
            value *= down;
            exponent += step;
        } else if (small && value < down * kBase) {
            value *= up;
            exponent -= step;
        }
    }
    return exponent;
}

/// The digits of a value below 4294967296, also as that library finds them.
Parts split(double value, unsigned decimals) {
    Parts parts{.whole = static_cast<std::uint32_t>(value), .decimals = decimals};
    for (std::uint32_t rest = parts.whole; rest >= kDecimal; rest /= kDecimal) {
        --parts.decimals;
    }
    const double scale = power_of_ten(parts.decimals);
    const double rest = (value - parts.whole) * scale;
    parts.fraction = static_cast<std::uint32_t>(rest);
    parts.fraction += static_cast<std::uint32_t>((rest - parts.fraction) * 2);
    if (parts.fraction >= scale) {
        parts.fraction = 0;
        ++parts.whole;
    }
    while (parts.fraction % kDecimal == 0 && parts.decimals > 0) {
        parts.fraction /= kDecimal;
        --parts.decimals;
    }
    return parts;
}

}  // namespace

std::string_view without_blanks(std::string_view text) {
    constexpr std::string_view kBlanks = " \t\n\v\f\r";
    const std::size_t first = text.find_first_not_of(kBlanks);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(kBlanks) - first + 1);
}

std::optional<float> parse_number(std::string_view text) {
    std::string_view rest = without_blanks(text);
    const bool negative = take(rest, '-');
    if (!negative) {
        take(rest, '+');
    }
    const bool hexadecimal = rest.starts_with("0x") || rest.starts_with("0X");
    if (hexadecimal) {
        rest.remove_prefix(2);
    }
    const std::optional<ReadNumber> read = read_digits(rest, hexadecimal ? kHexadecimal : kDecimal);
    if (!read.has_value()) {
        return std::nullopt;
    }
    const double size = magnitude(*read, hexadecimal);
    if (size > static_cast<double>(std::numeric_limits<float>::max())) {
        return std::nullopt;
    }
    const auto value = static_cast<float>(size);
    return negative ? -value : value;
}

std::optional<std::uint32_t> parse_unsigned(std::string_view text) {
    const std::string_view digits = without_blanks(text);
    std::uint32_t number = 0;
    const auto [rest, error] = std::from_chars(digits.begin(), digits.end(), number);
    if (error != std::errc{} || rest != digits.end()) {
        return std::nullopt;
    }
    return number;
}

std::string_view write_number(double value, Digits digits, NumberBuffer& target) {
    constexpr double kWithExponentFrom = 1e7;
    constexpr double kWithExponentUpTo = 1e-5;
    constexpr unsigned kFloatDecimals = 6;
    constexpr unsigned kDoubleDecimals = 9;
    const bool always = digits == Digits::All;
    double size = std::fabs(value);
    const int exponent = take_out_power(size, always ? 1.0 : kWithExponentUpTo, always ? kBase : kWithExponentFrom);
    Parts parts = split(size, digits == Digits::Float ? kFloatDecimals : kDoubleDecimals);
    parts.exponent = exponent;
    if (exponent != 0 && parts.whole == kDecimal) {
        parts.whole = 1;
        ++parts.exponent;
    }
    Characters characters(target);
    if (value < 0.0) {
        characters.put('-');
    }
    characters.put(parts.whole, 1);
    if (parts.decimals > 0) {
        characters.put('.');
        characters.put(parts.fraction, parts.decimals);
    }
    if (parts.exponent != 0) {
        characters.put('e');
        if (parts.exponent < 0) {
            characters.put('-');
        }
        characters.put(static_cast<std::uint32_t>(std::abs(parts.exponent)), 1);
    }
    return characters.view();
}

std::optional<std::string_view> write_fixed(float value, unsigned decimals, NumberBuffer& target) {
    constexpr double kLargest = 1'000'000.0;
    const double size = std::fabs(static_cast<double>(value));
    if (std::isnan(size) || size > kLargest) {
        return std::nullopt;
    }
    // The product of 24 and 20 bits is exact, so this rounds like "%.6f": to the nearest, halves to the even digit.
    const double scale = power_of_ten(decimals);
    const double scaled = std::nearbyint(size * scale);
    const double whole = std::floor(scaled / scale);
    Characters characters(target);
    if (std::signbit(value)) {
        characters.put('-');
    }
    characters.put(static_cast<std::uint32_t>(whole), 1);
    characters.put('.');
    characters.put(static_cast<std::uint32_t>(scaled - (whole * scale)), decimals);
    return characters.view();
}

}  // namespace ot3::control
