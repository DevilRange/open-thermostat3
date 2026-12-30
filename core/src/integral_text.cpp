#include "ot3/integral_text.h"

#include <charconv>
#include <limits>
#include <span>

#include "ot3/number_text.h"

namespace ot3::control {

namespace {

constexpr char kSeparator = ';';
constexpr unsigned kDecimals = 4;

}  // namespace

void IntegralText::append(std::string_view addition) {
    const std::span<char> places(characters_);
    for (const char character : addition) {
        places[length_] = character;
        ++length_;
    }
}

void IntegralText::append(std::uint32_t number) {
    std::array<char, std::numeric_limits<std::uint32_t>::digits10 + 1> digits{};
    const char* const end = std::to_chars(digits.begin(), digits.end(), number).ptr;
    append(std::string_view(digits.data(), end));
}

std::optional<float> parse_integral(std::string_view message) {
    return parse_number(message.substr(0, message.find(kSeparator)));
}

std::uint32_t parse_unix_time(std::string_view message) {
    const std::size_t separator = message.find(kSeparator);
    if (separator == std::string_view::npos) {
        return 0;
    }
    return parse_unsigned(message.substr(separator + 1)).value_or(0);
}

IntegralText format_integral_message(const IntegralMessage& message) {
    IntegralText text;
    NumberBuffer digits{};
    text.append(write_fixed(message.value, kDecimals, digits).value_or("nan"));
    if (message.unix_time_s != 0) {
        text.append(std::string_view(&kSeparator, 1));
        text.append(message.unix_time_s);
    }
    return text;
}

}  // namespace ot3::control
