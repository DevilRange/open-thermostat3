#include "ot3/whole_degrees.h"

#include <doctest/doctest.h>

#include <initializer_list>
#include <limits>

namespace ot3 {
namespace {

TEST_CASE("whole degrees: cut, and only the low byte") {
    CHECK(whole_degrees(0.0F) == 0);
    CHECK(whole_degrees(59.99F) == 59);
    CHECK(whole_degrees(255.5F) == 255);
    CHECK(whole_degrees(256.0F) == 0);
    CHECK(whole_degrees(301.0F) == 45);
    CHECK(whole_degrees(3.0e9F) == 0);  // above 2^31, still a whole number of 32 bits
    CHECK(whole_degrees(4294967040.0F) == 0);
    CHECK(whole_degrees(-0.5F) == 0);
    CHECK(whole_degrees(-1.0F) == 0xFF);
    CHECK(whole_degrees(-5.0F) == 0xFB);
    CHECK(whole_degrees(-300.0F) == 0xD4);
    CHECK(whole_degrees(-2147483520.0F) == 0x80);
}

TEST_CASE("whole degrees: not a number, or beyond 32 bits") {
    constexpr float kInfinity = std::numeric_limits<float>::infinity();
    for (const float too_large : {4294967296.0F, kInfinity, std::numeric_limits<float>::quiet_NaN()}) {
        CHECK(whole_degrees(too_large) == 0xFF);
    }
    for (const float too_small : {-2147483648.0F, -1.0e12F, -kInfinity}) {
        CHECK(whole_degrees(too_small) == 0);
    }
}

}  // namespace
}  // namespace ot3
