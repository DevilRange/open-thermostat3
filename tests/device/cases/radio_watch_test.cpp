// When the radio is reset, as a rule of its own without a radio (O1 in the names below). The times are our choice.
#include "ot3/bluetooth/radio_watch.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

namespace {

using ot3::bluetooth::RadioWatch;
using News = RadioWatch::News;
using Work = RadioWatch::Work;

constexpr std::uint32_t kSecondMs = 1'000;

/// Connections are wanted, and nothing runs.
constexpr RadioWatch::State kIdle{
    .is_ready = true, .is_scanning = false, .is_connecting = false, .wants_scan = false, .wants_connection = true};

/// Refuses a connection every second from `now_ms` on and returns the seconds until the reset.
std::uint32_t seconds_until_reset(RadioWatch& watch, std::uint32_t& now_ms, std::uint32_t& resets) {
    constexpr std::uint32_t kMostS = 5'000;
    for (std::uint32_t second = 0; second < kMostS; ++second, now_ms += kSecondMs) {
        watch.asked(now_ms, Work::Connection, false);
        const RadioWatch::Notice notice = watch.pass(now_ms, kIdle);
        REQUIRE(notice.news != News::WorksAgain);
        if (notice.news == News::ResetNow) {
            resets = notice.resets;
            return second;
        }
    }
    FAIL("no reset");
    return 0;
}

}  // namespace

TEST_CASE("O1: the time between two resets doubles up to an hour, and starts again when something has ended") {
    for (const std::uint32_t start_ms : {0U, 0xFFFF0000U}) {  // also over the wrap of the counter
        RadioWatch watch;
        std::uint32_t now_ms = start_ms;
        std::uint32_t resets = 0;
        std::vector<std::uint32_t> waits;
        for (std::uint32_t number = 1; number <= 9; ++number) {
            waits.push_back(seconds_until_reset(watch, now_ms, resets));
            CHECK(resets == number);
        }
        CHECK(waits == std::vector<std::uint32_t>{68, 136, 272, 544, 1088, 2176, 3600, 3600, 3600});
        RadioWatch::State connecting = kIdle;
        connecting.is_connecting = true;
        watch.asked(now_ms, Work::Connection, true);
        CHECK(watch.pass(now_ms, connecting).news == News::None);  // that it begins says nothing yet
        const RadioWatch::Notice back = watch.pass(now_ms, kIdle);
        CHECK(back.news == News::WorksAgain);
        CHECK(back.resets == 9);
        CHECK(watch.pass(now_ms, kIdle).news == News::None);  // told once
        CHECK(seconds_until_reset(watch, now_ms, resets) == 68);
        CHECK(resets == 1);
    }
}

TEST_CASE("O1: scans that follow each other within a pass: the radio works again when the first has ended") {
    RadioWatch watch;
    std::uint32_t now_ms = 0;
    std::uint32_t resets = 0;
    CHECK(seconds_until_reset(watch, now_ms, resets) == 68);
    RadioWatch::State scanning = kIdle;
    scanning.wants_scan = true;
    scanning.is_scanning = true;
    watch.asked(now_ms, Work::Scan, true);
    CHECK(watch.pass(now_ms, scanning).news == News::None);
    now_ms += 10 * kSecondMs;
    watch.asked(now_ms, Work::Scan, true);  // NimBLE accepts the next one only when the last one has ended
    CHECK(watch.pass(now_ms, scanning).news == News::WorksAgain);
    now_ms += 10 * kSecondMs;
    watch.asked(now_ms, Work::Scan, true);
    CHECK(watch.pass(now_ms, scanning).news == News::None);
}

TEST_CASE("O1: a scan that goes well does not hide that every connection is refused") {
    RadioWatch watch;
    RadioWatch::State state = kIdle;
    state.wants_scan = true;
    News news = News::None;
    std::uint32_t now_ms = 0;
    for (; news == News::None && now_ms < 100 * kSecondMs; now_ms += kSecondMs) {
        state.is_scanning = now_ms % (10 * kSecondMs) != 0;
        if (!state.is_scanning) {
            watch.asked(now_ms, Work::Scan, true);
        }
        watch.asked(now_ms, Work::Connection, false);
        news = watch.pass(now_ms, state).news;
    }
    CHECK(news == News::ResetNow);
    CHECK(now_ms <= 70 * kSecondMs);
}

TEST_CASE("O1: the time does not run while NimBLE is out of step or nobody wants a connection any more") {
    RadioWatch::State out_of_step = kIdle;
    out_of_step.is_ready = false;
    RadioWatch::State unwanted = kIdle;
    unwanted.wants_connection = false;
    for (const RadioWatch::State& pause : {out_of_step, unwanted}) {
        RadioWatch watch;
        watch.asked(0, Work::Connection, false);
        CHECK(watch.pass(60 * kSecondMs, kIdle).news == News::None);
        CHECK(watch.pass(61 * kSecondMs, pause).news == News::None);
        CHECK(watch.pass(1'000 * kSecondMs, kIdle).news == News::None);
        watch.asked(1'001 * kSecondMs, Work::Connection, false);
        CHECK(watch.pass(1'068 * kSecondMs, kIdle).news == News::None);
        CHECK(watch.pass(1'069 * kSecondMs, kIdle).news == News::ResetNow);
    }
}
