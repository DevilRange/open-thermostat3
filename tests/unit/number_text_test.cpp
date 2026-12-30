#include "ot3/number_text.h"

#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>

namespace {

using ot3::control::Digits;
using ot3::control::NumberBuffer;
using ot3::control::parse_number;

std::string written(double value, Digits digits) {
    NumberBuffer target{};
    return std::string(ot3::control::write_number(value, digits, target));
}

std::string fixed(float value, unsigned decimals) {
    NumberBuffer target{};
    return std::string(ot3::control::write_fixed(value, decimals, target).value_or("nothing"));
}

TEST_CASE("numbers are written as the JSON library of the original does it") {
    CHECK(written(0.0, Digits::Float) == "0");
    CHECK(written(-0.0, Digits::Float) == "0");
    CHECK(written(-21.5, Digits::Float) == "-21.5");
    CHECK(written(1.0000005, Digits::Float) == "1.000001");
    CHECK(written(1.0000005, Digits::Double) == "1.0000005");
    CHECK(written(0.05, Digits::Float) == "0.05");
    CHECK(written(1234567.8, Digits::Float) == "1234568");
    CHECK(written(1234567.8, Digits::Double) == "1234567.8");
    CHECK(written(9.9999999, Digits::Float) == "10");
}

TEST_CASE("very large and very small numbers have an exponent") {
    CHECK(written(9999999.0, Digits::Float) == "9999999");
    CHECK(written(1e7, Digits::Float) == "1e7");
    CHECK(written(9.9999999e9, Digits::Float) == "1e10");
    CHECK(written(0.00002, Digits::Float) == "0.00002");
    CHECK(written(0.00001, Digits::Float) == "1e-5");
    CHECK(written(9.9999999e-9, Digits::Float) == "1e-8");
    CHECK(written(-1.234567891e-308, Digits::Double) == "-1.234567891e-308");
    CHECK(written(45.099998474, Digits::All) == "4.509999847e1");
    CHECK(written(1.0, Digits::All) == "1");
    CHECK(written(10.0, Digits::All) == "1e1");
}

TEST_CASE("a fixed number of decimals, rounded as printf does") {
    CHECK(fixed(20.25F, 1) == "20.2");
    CHECK(fixed(20.75F, 1) == "20.8");
    CHECK(fixed(9.96F, 1) == "10.0");
    CHECK(fixed(-0.04F, 1) == "-0.0");
    CHECK(fixed(0.5F, 2) == "0.50");
    CHECK(fixed(39.0625F, 4) == "39.0625");
    CHECK(fixed(1'000'000.0F, 4) == "1000000.0000");
    CHECK(fixed(-1'000'000.0F, 6) == "-1000000.000000");
    CHECK(fixed(12.345F, 6) == "12.345000");
    CHECK(fixed(47.4979F, 6) == "47.497898");  // a float has no more digits
    CHECK(fixed(-0.0000005F, 6) == "-0.000000");
    CHECK(fixed(1'000'001.0F, 1) == "nothing");
    CHECK(fixed(std::numeric_limits<float>::quiet_NaN(), 1) == "nothing");
}

TEST_CASE("a fixed number of decimals: the same text as printf for every size") {
    for (unsigned decimals = 1; decimals <= 6; ++decimals) {
        for (std::uint32_t bits = 0; bits <= std::bit_cast<std::uint32_t>(1'000'000.0F); bits += 99'991) {
            const auto value = std::bit_cast<float>(bits);
            std::array<char, 32> expected{};
            (void)std::snprintf(expected.data(), expected.size(), "%.*f", static_cast<int>(decimals),
                                static_cast<double>(value));
            REQUIRE(fixed(value, decimals) == expected.data());
        }
    }
}

TEST_CASE("numbers with many digits or a large exponent are read") {
    CHECK(parse_number("20.123456789012345678901234567890") == 20.123457F);
    CHECK(parse_number("123456789012345678901234567890") == 1.2345679e29F);
    CHECK(parse_number("0." + std::string(40, '0') + "1") == 1e-41F);
    CHECK(parse_number("3.4028234e38") == std::numeric_limits<float>::max());
    CHECK_FALSE(parse_number("3.4028236e38").has_value());
    CHECK(parse_number("1e-9999999999") == 0.0F);
    CHECK(parse_number("0e9999999999") == 0.0F);
    CHECK_FALSE(parse_number("1e9999999999").has_value());
    CHECK_FALSE(parse_number(std::string(20000, '9')).has_value());
    CHECK(parse_number("0." + std::string(20000, '0') + "1") == 0.0F);
}

TEST_CASE("hexadecimal numbers are read") {
    CHECK(parse_number("0xfF") == 255.0F);
    CHECK(parse_number("0x1.8p1") == 3.0F);
    CHECK(parse_number("0X1P-1") == 0.5F);
    CHECK(parse_number("0x100000000000000000") == 0x1p68F);
    for (const char* text : {"0x1p", "0x1e+1", "0x.", "0x1g", "1p1"}) {
        CAPTURE(text);
        CHECK_FALSE(parse_number(text).has_value());
    }
}

TEST_CASE("an exponent needs a digit") {
    CHECK(parse_number("1e+1") == 10.0F);
    CHECK(parse_number("1E-1") == 0.1F);
    for (const char* text : {"1e", "1e+", "1e-", "1e5.5", "1ee5"}) {
        CAPTURE(text);
        CHECK_FALSE(parse_number(text).has_value());
    }
}

}  // namespace
