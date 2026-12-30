#include "ot3/ot_time.h"

#include <doctest/doctest.h>

#include <array>
#include <limits>

namespace ot3::link {
namespace {

constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();
constexpr std::array<bool, 2> kBoth = {false, true};

TEST_CASE("later: away from the wrap both ways of comparing agree") {
    for (const bool wrap_safe : kBoth) {
        CHECK(is_later(1001, 1000, wrap_safe));
        CHECK_FALSE(is_later(1000, 1000, wrap_safe));
        CHECK_FALSE(is_later(999, 1000, wrap_safe));
    }
}

TEST_CASE("D1: a moment after the counter wrap is later than one before it") {
    CHECK(is_later(5, kCounterMax, true));
    CHECK_FALSE(is_later(kCounterMax, 5, true));
    CHECK_FALSE(is_later(5, kCounterMax, false));
}

TEST_CASE("deadline passes after its moment, not at it") {
    for (const bool wrap_safe : kBoth) {
        Deadline deadline(wrap_safe);
        CHECK_FALSE(deadline.is_set());
        CHECK_FALSE(deadline.has_passed(kCounterMax));
        deadline.set(1000, 100);
        CHECK(deadline.is_set());
        CHECK_FALSE(deadline.has_passed(1100));
        CHECK(deadline.has_passed(1101));
        deadline.clear();
        CHECK_FALSE(deadline.has_passed(1101));
    }
}

TEST_CASE("D1: a deadline just before the counter wrap passes after it") {
    Deadline ours(true);
    ours.set(kCounterMax - 150, 100);
    CHECK(ours.has_passed(0));

    Deadline original(false);
    original.set(kCounterMax - 150, 100);
    CHECK_FALSE(original.has_passed(0));
    CHECK_FALSE(original.has_passed(kCounterMax / 2));
}

TEST_CASE("D1: a deadline of exactly 0 is a deadline") {
    Deadline ours(true);
    ours.set(kCounterMax - 99, 100);
    CHECK(ours.is_set());
    CHECK_FALSE(ours.has_passed(0));
    CHECK(ours.has_passed(1));

    Deadline original(false);
    original.set(kCounterMax - 99, 100);
    CHECK_FALSE(original.is_set());
}

TEST_CASE("log clock: no two entries have the same time") {
    LogClock clock(true);
    CHECK(clock.next(0) == 0);
    CHECK(clock.next(0) == 1);
    CHECK(clock.next(1) == 2);
    CHECK(clock.next(10) == 10);
}

TEST_CASE("D1: the log clock goes on after the counter wrap") {
    LogClock ours(true);
    CHECK(ours.next(kCounterMax) == kCounterMax);
    CHECK(ours.next(kCounterMax) == 0);
    CHECK(ours.next(500) == 500);

    LogClock original(false);
    CHECK(original.next(kCounterMax - 5) == kCounterMax - 5);
    CHECK(original.next(500) == kCounterMax - 4);
}

}  // namespace
}  // namespace ot3::link
