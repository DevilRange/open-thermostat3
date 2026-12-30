// B186 and B187: Hybrid when the outside temperature has been lost, and when it comes back.
#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "hybrid_bench.h"

namespace {

using namespace ot3::hybrid;
using ot3::test::hybrid_with;
using ot3::test::HybridBench;
using ot3::test::kHybridOriginal;
using ot3::test::near;
using Fixes = HybridDeviations;

constexpr int kHourS = 3600;
constexpr int kDayS = 24 * kHourS;
constexpr int kHoldS = 4 * kHourS;  // so long the last value counts

/// Target 21, so the heating limit is at 18 °C outside. The room is 0.8 K too cold: too little to override the limit.
struct LostBench : HybridBench {
    explicit LostBench(const Fixes& fixes, float outside_c = 20.0F) : HybridBench({}, fixes) {
        inputs.target_c = 21.0F;
        inputs.room_c = 20.2F;
        inputs.outside_c = outside_c;
        run(60);
    }
    void lose_outside() { inputs.outside_c = kNoValue; }
    /// Steps of 10 s, for long times.
    void live(int seconds) {
        for (int i = 0; i < seconds; i += 10) {
            inputs.now_ms = inputs.now_ms + 10'000;
            algorithm.step(inputs);
        }
    }
    bool limited() const { return algorithm.result().decision.heating_limited; }
    bool heats() const { return algorithm.result().decision.heat; }
};

TEST_CASE("hybrid B186: the heating limit ends when the outside value is lost") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        LostBench bench(is_fixed ? hybrid_with({&Fixes::limit_needs_outside}) : kHybridOriginal);
        CHECK(bench.limited());
        bench.lose_outside();
        bench.run(kHoldS);
        CHECK_FALSE(bench.algorithm.result().on_fallback);
        CHECK(bench.limited());
        bench.run();  // the first pass without a value that counts
        CHECK(bench.algorithm.result().on_fallback);
        CHECK(bench.limited() == !is_fixed);
        bench.live(3 * kDayS);
        CHECK(bench.limited() == !is_fixed);
        CHECK(bench.heats() == is_fixed);
        CHECK(bench.algorithm.result().outside_mean_c == 20.0F);  // what is shown stays the last one
    }
}

TEST_CASE("hybrid B186: when the value comes back, the limit follows the weather of now") {
    struct Return {
        std::string name;
        int lost_s;
        float outside_c;
        float mean_c;
        bool limited;
    };
    const std::vector<Return> returns{
        {"as warm as before", 2 * kDayS, 20.0F, 20.0F, true},
        {"cold", 2 * kDayS, 5.0F, 5.0F, false},
        {"cold after 5 of the 25 hours of the filter", 5 * kHourS, 5.0F, 17.0F, false},
        {"a little colder after 5 hours", 5 * kHourS, 18.0F, 19.6F, true},
        {"before it counted as lost", kHoldS, 5.0F, 20.0F, true},
    };
    for (const Return& back : returns) {
        for (const bool is_fixed : {false, true}) {
            CAPTURE(back.name);
            CAPTURE(is_fixed);
            LostBench bench(is_fixed ? hybrid_with({&Fixes::limit_needs_outside}) : kHybridOriginal);
            bench.lose_outside();
            bench.live(back.lost_s - 10);
            bench.inputs.outside_c = back.outside_c;
            bench.live(10);
            CHECK_FALSE(bench.algorithm.result().on_fallback);
            CHECK(bench.limited() == (back.limited || !is_fixed));
            CHECK(bench.algorithm.result().outside_mean_c == near(is_fixed ? back.mean_c : 20.0F).epsilon(0.001));
            const float mean_c = bench.algorithm.result().outside_mean_c;
            bench.live(10);  // from here on as always
            CHECK(bench.algorithm.result().outside_mean_c == near(mean_c).epsilon(0.001));
        }
    }
}

TEST_CASE("hybrid B186 with B72: neither the loss nor the return of the value moves the trim by a jump") {
    for (const bool waits : {false, true}) {
        for (const float integral_k : {5.0F, 0.0F, -3.0F}) {
            CAPTURE(waits);
            CAPTURE(integral_k);
            Fixes fixes;
            fixes.trim_waits_without_request = waits;
            LostBench bench(fixes);
            bench.algorithm.set_trim_integral(integral_k);
            bench.lose_outside();
            bench.live(kHoldS);
            CHECK(bench.limited());
            const float held_k = bench.algorithm.learned().trim_integral_k;
            CHECK(held_k >= integral_k);  // the room is too cold, so it may rise
            bench.live(kDayS);
            CHECK(bench.heats());
            CHECK(bench.algorithm.learned().trim_integral_k == held_k);  // the fallback has one of its own
            const float before_c = bench.algorithm.result().decision.flow_c;
            bench.inputs.outside_c = 5.0F;
            float last_c = before_c;
            for (int i = 0; i < kHourS; i += 10) {
                bench.live(10);
                CHECK_FALSE(bench.limited());
                CHECK(bench.heats());
                const float flow_c = bench.algorithm.result().decision.flow_c;
                CHECK(flow_c - last_c <= 1.5F / 6 + 0.001F);  // the ramp: 1.5 K a minute
                last_c = flow_c;
            }
        }
    }
}

/// Hours in which Hybrid took a value for valid that was lost at the start.
int hours_with_old_value(const Fixes& fixes, int days) {
    LostBench bench(fixes, 5.0F);
    bench.lose_outside();
    int hours = 0;
    for (int hour = 1; hour <= 24 * days; ++hour) {
        bench.inputs.now_ms = bench.inputs.now_ms + (kHourS * 1000U);
        hours += bench.algorithm.step(bench.inputs).on_fallback ? 0 : 1;
    }
    return hours;
}

TEST_CASE("hybrid B187: a lost value does not count again when the millisecond counter starts anew") {
    const Fixes fixed = hybrid_with({&Fixes::lost_outside_stays_lost});
    // The counter starts anew every 1193.05 hours; then the old value counts for 4 full ones.
    CHECK(hours_with_old_value(kHybridOriginal, 50) == 4 + 4);
    CHECK(hours_with_old_value(kHybridOriginal, 100) == 4 + 4 + 4);
    CHECK(hours_with_old_value(fixed, 50) == 4);
    CHECK(hours_with_old_value(fixed, 100) == 4);
}

TEST_CASE("hybrid B187: also when another algorithm heated meanwhile") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        LostBench bench(is_fixed ? hybrid_with({&Fixes::lost_outside_stays_lost}) : kHybridOriginal, 5.0F);
        bench.lose_outside();
        for (int hour = 1; hour <= 1194; ++hour) {
            bench.inputs.now_ms = bench.inputs.now_ms + (kHourS * 1000U);
            bench.algorithm.skip(bench.inputs.now_ms);
        }
        CHECK(bench.run().on_fallback == is_fixed);
        bench.inputs.outside_c = 5.0F;  // a new value counts at once
        CHECK_FALSE(bench.run().on_fallback);
    }
}

}  // namespace
