#include "ot3/screen/line_text.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdio>
#include <limits>
#include <random>
#include <string>

namespace {

using ot3::screen::LineText;
using ot3::screen::temperature_text;

std::string decimal(float value, int decimals) {
    return std::string(LineText().append_decimal(value, decimals).view());
}

std::string printed(float value, int decimals) {
    std::array<char, 64> text{};
    static_cast<void>(std::snprintf(text.data(), text.size(), "%.*f", decimals, static_cast<double>(value)));
    return text.data();
}

TEST_CASE("temperatures as the original writes them") {
    CHECK(temperature_text(20.62F, 1).view() == "20.6\u00b0C");
    CHECK(temperature_text(20.65F, 1).view() == "20.6\u00b0C");  // the stored value is a little smaller
    CHECK(temperature_text(-15.25F, 1).view() == "-15.2\u00b0C");
    CHECK(temperature_text(-0.04F, 1).view() == "-0.0\u00b0C");
    CHECK(temperature_text(21.25F, 2).view() == "21.25\u00b0C");
    CHECK(temperature_text(std::numeric_limits<float>::quiet_NaN(), 1).view() == "nan\u00b0C");
    CHECK(temperature_text(-std::numeric_limits<float>::infinity(), 1).view() == "-inf\u00b0C");
}

TEST_CASE("decimals agree with printf") {
    std::mt19937 random(1);
    std::uniform_real_distribution<float> value(-2000.0F, 2000.0F);
    for (int i = 0; i < 20000; ++i) {
        const float number = value(random);
        CHECK(decimal(number, 1) == printed(number, 1));
        CHECK(decimal(number, 2) == printed(number, 2));
        CHECK(decimal(number, 0) == printed(number, 0));
    }
    for (int eighths = -800; eighths <= 800; ++eighths) {  // many exact halves
        const float number = static_cast<float>(eighths) / 8.0F;
        CHECK(decimal(number, 1) == printed(number, 1));
        CHECK(decimal(number, 2) == printed(number, 2));
        CHECK(decimal(number, 0) == printed(number, 0));
    }
}

TEST_CASE("numbers too large to be a temperature") {
    CHECK(decimal(4e8F, 1) == "inf");
    CHECK(decimal(3.9e8F, 1) == printed(3.9e8F, 1));
    CHECK(decimal(std::numeric_limits<float>::max(), 2) == "inf");
}

TEST_CASE("whole numbers") {
    CHECK(LineText().append_whole(0).view() == "0");
    CHECK(LineText().append_whole(4294967295U).view() == "4294967295");
}

TEST_CASE("a text that does not fit ends visibly") {
    const std::string fits(LineText::kCapacity, 'x');
    CHECK(LineText().append(fits).view() == fits);
    LineText text;
    text.append(fits).append("y");
    CHECK(text.view() == std::string(LineText::kCapacity - 3, 'x') + "...");
    CHECK(std::string(text.c_str()).size() == LineText::kCapacity);
    text.append("more");
    CHECK(text.view().size() == LineText::kCapacity);
}

}  // namespace
