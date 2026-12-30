#include "short_text.h"

#include <charconv>
#include <cmath>

namespace ot3::network {

NumberText number_text(std::uint32_t number) {
    std::array<char, kLongestNumber> digits{};
    NumberText text;
    text.add(std::string_view(digits.data(), std::to_chars(digits.begin(), digits.end(), number).ptr));
    return text;
}

NumberText number_text(float number, Decimals decimals) {
    constexpr std::uint32_t kTen = 10;
    constexpr double kTooLarge = 1e7;
    NumberText text;
    const double size = std::fabs(static_cast<double>(number));
    if (!(size < kTooLarge)) {
        return text.add("nan");
    }
    std::uint32_t scale = 1;
    for (auto i = static_cast<unsigned>(decimals); i > 0; --i) {
        scale *= kTen;
    }
    // The product is exact, so this rounds to the nearest, halves to the even digit.
    const auto scaled = static_cast<std::uint32_t>(std::nearbyint(size * scale));
    text.add(std::signbit(number) ? "-" : "").add(number_text(scaled / scale).view());
    if (decimals == Decimals::None) {
        return text;
    }
    const std::uint32_t fraction = scaled % scale;
    text.add(decimals == Decimals::Two && fraction < kTen ? ".0" : ".");
    return text.add(number_text(fraction).view());
}

}  // namespace ot3::network
