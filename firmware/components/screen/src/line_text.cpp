#include "ot3/screen/line_text.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

#include "texts.h"

namespace ot3::screen {
namespace {

constexpr std::string_view kCutMark = "...";
constexpr std::uint32_t kBase = 10;
// Counted in the last decimal. Larger numbers do not occur on a thermostat and are shown like infinity.
constexpr double kTooLarge = 4e9;

}  // namespace

LineText& LineText::append(std::string_view part) {
    const auto at = [this](std::size_t position) {
        return std::next(bytes_.begin(), static_cast<std::ptrdiff_t>(position));
    };
    const std::size_t fits = std::min(part.size(), kCapacity - size_);
    std::copy_n(part.begin(), fits, at(size_));
    size_ += fits;
    if (fits < part.size()) {
        std::copy(kCutMark.begin(), kCutMark.end(), at(size_ - kCutMark.size()));
    }
    return *this;
}

LineText& LineText::append_whole(std::uint32_t value) {
    std::array<char, std::numeric_limits<std::uint32_t>::digits10 + 1> digits{};
    std::size_t count = 0;
    for (auto digit = digits.rbegin(); count == 0 || value > 0; ++digit, ++count) {
        *digit = static_cast<char>('0' + (value % kBase));
        value /= kBase;
    }
    return append(std::string_view(digits.data(), digits.size()).substr(digits.size() - count));
}

LineText& LineText::append_decimal(float value, int decimals) {
    if (std::isnan(value)) {
        return append("nan");
    }
    if (std::signbit(value)) {
        append("-");
    }
    std::uint32_t unit = 1;
    for (int i = 0; i < decimals; ++i) {
        unit *= kBase;
    }
    // A float times 10 or 100 is exact in a double, so this is the only rounding.
    const double scaled = std::nearbyint(std::fabs(static_cast<double>(value)) * static_cast<double>(unit));
    if (scaled >= kTooLarge) {
        return append("inf");
    }
    const auto number = static_cast<std::uint32_t>(scaled);
    append_whole(number / unit);
    if (decimals > 0) {
        append(".");
        for (std::uint32_t digit = unit / kBase; digit > 0; digit /= kBase) {
            append_whole(number / digit % kBase);
        }
    }
    return *this;
}

LineText temperature_text(float value_c, int decimals) {
    LineText text;
    text.append_decimal(value_c, decimals).append(texts::kDegreesCelsius);
    return text;
}

LineText measured_text(float value_c, bool dashes) {
    if (!dashes || !std::isnan(value_c)) {
        return temperature_text(value_c, 1);
    }
    LineText text;
    text.append(texts::kNoValue).append(texts::kDegreesCelsius);
    return text;
}

}  // namespace ot3::screen
