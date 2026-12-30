#include "ot3/elapsed.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>
#include <limits>

namespace {

constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();

TEST_CASE("elapsed time without a wrap") {
    CHECK(ot3::elapsed_ms(1500, 1000) == 500);
    CHECK(ot3::elapsed_ms(1000, 1000) == 0);
}

TEST_CASE("elapsed time across the counter wrap") {
    CHECK(ot3::elapsed_ms(0, kCounterMax) == 1);
    CHECK(ot3::elapsed_ms(400, kCounterMax - 599) == 1000);
}

TEST_CASE("a duration has elapsed at its limit, not before") {
    CHECK_FALSE(ot3::has_elapsed(1999, 1000, 1000));
    CHECK(ot3::has_elapsed(2000, 1000, 1000));
    CHECK_FALSE(ot3::has_elapsed(398, kCounterMax - 600, 1000));
    CHECK(ot3::has_elapsed(399, kCounterMax - 600, 1000));
}

TEST_CASE("a stamp at most 60 s ahead of now is new, any other one is as old as the counter says") {
    constexpr std::uint32_t kDayMs = 86'400'000;
    for (const std::uint32_t now_ms : {0U, 1U, 59'999U, 1'000'000U, 1U << 31U, kCounterMax - 5, kCounterMax}) {
        CAPTURE(now_ms);
        for (const std::uint32_t lead_ms : {0U, 1U, 1'000U, 10'000U, 60'000U}) {
            CHECK(ot3::stamp_age_ms(now_ms, now_ms + lead_ms) == 0);
        }
        CHECK(ot3::stamp_age_ms(now_ms, now_ms + 60'001) == kCounterMax - 60'000);
        for (const std::uint32_t age_ms : {1U, 120'000U, 25 * kDayMs, 40 * kDayMs, 49 * kDayMs}) {
            CHECK(ot3::stamp_age_ms(now_ms, now_ms - age_ms) == age_ms);
        }
    }
}

}  // namespace
