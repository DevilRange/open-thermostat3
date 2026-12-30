#include "ot3/optimum_start.h"

#include <doctest/doctest.h>

#include <cmath>

namespace {

using namespace ot3::schedule;

constexpr std::int64_t kMinute = 60;
constexpr std::int64_t kHour = 3600;

/// 2 K too cold one hour before the point, at 30 minutes per kelvin.
struct Bench {
    /// One check so many seconds after the beginning.
    bool check(std::int64_t second) {
        input.now_s = second;
        return optimum_start.check(input);
    }
    OptimumStart optimum_start{30.0F, true};
    OptimumStart::Input input{.enabled = true,
                              .now_s = 0,
                              .next = {.unix_s = kHour, .value_c = 21.0F},
                              .target_c = 21.0F,
                              .setpoint_c = 18.0F,
                              .room_c = 19.0F,
                              .outside_c = NAN,
                              .most_minutes = 180};
};

TEST_CASE("the stored rate: below 10 means none") {
    CHECK(OptimumStart(9.99F, true).minutes_per_k() == 30.0F);
    CHECK(OptimumStart(10.0F, true).minutes_per_k() == 10.0F);
    CHECK(OptimumStart(500.0F, true).minutes_per_k() == 500.0F);
}

TEST_CASE("the lead time grows with the cold outside and has limits") {
    CHECK(lead_minutes(30.0F, 2.0F, NAN, 180.0F) == 60.0F);
    CHECK(lead_minutes(30.0F, 2.0F, 15.0F, 180.0F) == 60.0F);
    CHECK(static_cast<double>(lead_minutes(30.0F, 2.0F, -10.0F, 180.0F)) == doctest::Approx(96.0));
    CHECK(lead_minutes(30.0F, 2.0F, 50.0F, 180.0F) == 30.0F);
    CHECK(lead_minutes(30.0F, 2.0F, NAN, 45.0F) == 45.0F);
    CHECK(lead_minutes(30.0F, -2.0F, NAN, 45.0F) == 0.0F);
}

TEST_CASE("no early start for a room that is warm, nor for a point that is not above the setpoint") {
    Bench warm;
    warm.input.room_c = 20.9F;
    CHECK_FALSE(warm.check(kHour));
    Bench lower;
    lower.input.setpoint_c = 21.0F;
    CHECK_FALSE(lower.check(kHour));
    Bench off;
    off.input.enabled = false;
    CHECK_FALSE(off.check(kHour));
}

TEST_CASE("the edges of learning") {
    CHECK(learned_rate(30.0F, 1.0F) == 30.0F);
    CHECK(learned_rate(30.0F, 400.0F) == 30.0F);
    CHECK(learned_rate(30.0F, NAN) == 30.0F);
    CHECK(learned_rate(10.0F, 1.5F) == 10.0F);
    CHECK(learned_rate(120.0F, 399.0F) == 120.0F);
}

TEST_CASE("starts in the calculated second and only once") {
    Bench bench;
    bench.input.next.unix_s = 2 * kHour;
    CHECK_FALSE(bench.check(kHour - 1));
    CHECK_FALSE(bench.optimum_start.running());
    CHECK(bench.check(kHour));
    CHECK(bench.optimum_start.running());
    bench.input.setpoint_c = 21.0F;
    CHECK_FALSE(bench.check(kHour + kMinute));
}

TEST_CASE("a deficit of 0.3 K or less teaches nothing") {
    for (const float room_c : {20.75F, 20.68F}) {
        CAPTURE(room_c);
        Bench bench;
        bench.input.room_c = room_c;
        CHECK(bench.check(kHour - (5 * kMinute)));
        bench.input.setpoint_c = 21.0F;
        bench.input.room_c = 20.9F;
        CHECK_FALSE(bench.check(kHour - kMinute));
        CHECK_FALSE(bench.optimum_start.running());
        CHECK((bench.optimum_start.minutes_per_k() == 30.0F) == (room_c == 20.75F));
    }
}

TEST_CASE("the time of the point passes: only a warm room teaches") {
    for (const bool warm : {true, false}) {
        CAPTURE(warm);
        Bench bench;
        CHECK(bench.check(0));
        bench.input.setpoint_c = 21.0F;
        CHECK_FALSE(bench.check(kHour));
        CHECK(bench.optimum_start.running());
        bench.input.room_c = warm ? 20.9F : 20.7F;
        CHECK_FALSE(bench.check(kHour + (20 * kMinute)));
        CHECK_FALSE(bench.optimum_start.running());
        CHECK(static_cast<double>(bench.optimum_start.minutes_per_k()) == doctest::Approx(warm ? 32.0 : 30.0));
    }
}

TEST_CASE("a changed setpoint ends it without learning") {
    Bench bench;
    CHECK(bench.check(0));
    bench.input.setpoint_c = 20.68F;
    bench.input.room_c = 20.9F;
    CHECK_FALSE(bench.check(20 * kMinute));
    CHECK_FALSE(bench.optimum_start.running());
    CHECK(bench.optimum_start.minutes_per_k() == 30.0F);
}

TEST_CASE("another sensor than at the start teaches nothing, also if the first one is back (F01)") {
    for (const bool at_start : {false, true}) {
        for (const bool is_back : {false, true}) {
            CAPTURE(at_start);
            CAPTURE(is_back);
            Bench bench;
            bench.input.on_fallback = at_start;
            CHECK(bench.check(0));
            bench.input.setpoint_c = 21.0F;
            bench.input.on_fallback = !at_start;
            CHECK_FALSE(bench.check(20 * kMinute));
            CHECK(bench.optimum_start.running());  // only the learning ends
            bench.input.on_fallback = at_start == is_back;
            bench.input.room_c = 20.9F;
            CHECK_FALSE(bench.check(30 * kMinute));
            CHECK_FALSE(bench.optimum_start.running());
            CHECK(bench.optimum_start.minutes_per_k() == 30.0F);
        }
    }
}

TEST_CASE("a difference that becomes known meanwhile teaches nothing, one that was known before does no harm (F01)") {
    for (const bool was_known : {false, true}) {
        CAPTURE(was_known);
        Bench bench;
        bench.input.on_fallback = true;
        bench.input.is_corrected = was_known;
        CHECK(bench.check(0));
        bench.input.setpoint_c = 21.0F;
        bench.input.is_corrected = true;
        CHECK_FALSE(bench.check(20 * kMinute));
        CHECK(bench.optimum_start.running());  // only the learning ends
        bench.input.room_c = 21.0F;
        CHECK_FALSE(bench.check(40 * kMinute));  // 20 minutes per kelvin
        CHECK(static_cast<double>(bench.optimum_start.minutes_per_k()) == doctest::Approx(was_known ? 28.0 : 30.0));
    }
}

TEST_CASE(
    "the next start teaches again, and so does one with the built-in sensor from the beginning to the end (F01)") {
    Bench bench;
    CHECK(bench.check(0));
    bench.input.setpoint_c = 21.0F;
    bench.input.on_fallback = true;
    bench.input.room_c = 21.0F;
    CHECK_FALSE(bench.check(10 * kMinute));
    CHECK(bench.optimum_start.minutes_per_k() == 30.0F);
    bench.input.next.unix_s = 3 * kHour;
    bench.input.setpoint_c = 18.0F;
    bench.input.room_c = 19.0F;
    CHECK(bench.check(2 * kHour));
    bench.input.setpoint_c = 21.0F;
    bench.input.room_c = 21.0F;
    CHECK_FALSE(bench.check((2 * kHour) + (40 * kMinute)));  // 20 minutes per kelvin
    CHECK(static_cast<double>(bench.optimum_start.minutes_per_k()) == doctest::Approx(28.0));
}

TEST_CASE("a rate that was forgotten: 30 again, and an early start that is running still learns") {
    Bench bench;
    bench.optimum_start = OptimumStart(80.0F, true);
    CHECK(bench.check(0));
    bench.optimum_start.forget_rate();
    CHECK(bench.optimum_start.minutes_per_k() == 30.0F);
    CHECK(bench.optimum_start.running());
    bench.input.setpoint_c = 21.0F;
    bench.input.room_c = 21.0F;
    CHECK_FALSE(bench.check(40 * kMinute));  // 20 minutes per kelvin: 0.8 x 30 + 0.2 x 20
    CHECK(static_cast<double>(bench.optimum_start.minutes_per_k()) == doctest::Approx(28.0));
}

TEST_CASE("switched off it stands still") {
    Bench bench;
    CHECK(bench.check(0));
    bench.input.enabled = false;
    CHECK_FALSE(bench.check(2 * kHour));
    CHECK(bench.optimum_start.running());
}

}  // namespace
