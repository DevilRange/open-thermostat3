#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>

#include "hybrid_bench.h"
#include "nothing_known.h"
#include "ot3/hybrid_demand.h"
#include "ot3/hybrid_statistics.h"

// The fixes of HybridDeviations in the demand, the statistics and the learned values, each against the original.

namespace {

using namespace ot3::hybrid;
using doctest::Approx;
using ot3::test::hybrid_with;
using ot3::test::HybridBench;
using ot3::test::kHybridOriginal;
using ot3::test::near;
using Fixes = HybridDeviations;

/// The demand stage alone, 5 degC outside and the target reached.
struct DemandBench {
    explicit DemandBench(const HybridDeviations& deviations) : stage(deviations) {
        pass.in.target_c = 20.0F;
        pass.in.outside_c = 5.0F;
        pass.in.heating_enabled = true;
        pass.dt_s = 1.0F;
        set_error(0.0F);
    }
    void set_error(float error_k) {
        pass.error_k = error_k;
        pass.in.room_c = pass.in.target_c - error_k;
    }
    void run(int seconds) {
        for (int i = 0; i < seconds; ++i) {
            pass.in.now_ms = pass.in.now_ms + 1000;
            stage.follow_outside(pass, settings);
            (void)stage.follow_target(pass, settings, settings.flow_at_design_c);
            stage.step(pass, settings, settings.flow_at_design_c, limits);
        }
    }
    float integral() const { return stage.trim_integral_k(); }

    Settings settings;
    DemandStage stage;
    Pass pass = ot3::test::kNoPass;
    DemandLimits limits;
};

TEST_CASE("hybrid B72: the trim does not fall below 0 while no heat is requested") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        DemandBench bench(is_fixed ? hybrid_with({&Fixes::trim_waits_without_request}) : kHybridOriginal);
        SUBCASE("too warm, no request") {
            bench.limits.no_request = true;
            bench.set_error(-1.0F);
            bench.run(3600);
            CHECK((bench.integral() == 0.0F) == is_fixed);
        }
        SUBCASE("too warm, no request, integral above 0") {
            bench.limits.no_request = true;
            bench.stage.set_trim_integral(5.0F, bench.settings);
            bench.set_error(-0.8F);
            bench.run(1200);
            CHECK(bench.integral() > 1.0F);
            CHECK(bench.integral() < 4.8F);
            const float falls_to = bench.integral();
            bench.run(14'400);
            CHECK(falls_to > 1.0F);
            CHECK((bench.integral() == 0.0F) == is_fixed);
            CHECK((bench.integral() < -1.0F) == !is_fixed);
        }
        SUBCASE("too warm, no request, integral below 0") {
            bench.limits.no_request = true;
            bench.stage.set_trim_integral(-3.0F, bench.settings);
            bench.set_error(-0.8F);
            bench.run(3600);
            CHECK((bench.integral() == -3.0F) == is_fixed);
            CHECK((bench.integral() < -3.2F) == !is_fixed);
        }
        SUBCASE("too cold, no request, integral below 0: it rises, not at once to 0") {
            bench.limits.no_request = true;
            bench.stage.set_trim_integral(-3.0F, bench.settings);
            bench.set_error(0.8F);
            bench.run(600);
            CHECK(bench.integral() > -2.9F);
            CHECK(bench.integral() < -1.0F);
        }
        SUBCASE("too cold, no request: it may rise, so that heating can start") {
            bench.limits.no_request = true;
            bench.set_error(1.0F);
            bench.run(3600);
            CHECK(bench.integral() > 0.5F);
        }
        SUBCASE("too warm while heating") {
            bench.set_error(-1.0F);
            bench.run(3600);
            CHECK(bench.integral() < -0.5F);
        }
        SUBCASE("heating off, too warm") {
            bench.pass.in.heating_enabled = false;
            bench.limits.no_request = true;
            bench.set_error(-1.0F);
            bench.run(3600);
            CHECK((bench.integral() == 0.0F) == is_fixed);
        }
        SUBCASE("heating off, too cold") {
            bench.pass.in.heating_enabled = false;
            bench.limits.no_request = true;
            bench.set_error(1.0F);
            bench.run(3600);
            CHECK((bench.integral() == 0.0F) == is_fixed);
        }
    }
}

TEST_CASE("hybrid B72: the governor tells when no heat is requested") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        HybridBench bench({}, is_fixed ? hybrid_with({&Fixes::trim_waits_without_request}) : kHybridOriginal);
        SUBCASE("idle in a warm room, since the start") {
            bench.inputs.room_c = 21.0F;
            CHECK(bench.run(3600).decision.state == State::Idle);
        }
        SUBCASE("frost protection, with a target below the room temperature") {
            bench.inputs.room_c = 5.5F;
            bench.inputs.target_c = 5.0F;
            CHECK(bench.run(3600).decision.state == State::Frost);
        }
        SUBCASE("open window, after the room was as cold as wanted") {
            bench.run();
            bench.inputs.room_c = 25.0F;
            bench.inputs.boiler.ch_active = true;
            bench.run(100);
            bench.algorithm.set_trim_integral(0.0F);
            for (int i = 0; i < 4; ++i) {
                bench.inputs.room_c -= 1.0F;
                bench.run(10);
            }
            CHECK(bench.run(1200).window_open);
            CHECK(bench.algorithm.result().decision.state == State::Idle);
        }
        SUBCASE("heating limit") {
            bench.inputs.outside_c = 18.0F;
            bench.run();
            bench.algorithm.set_trim_integral(0.0F);
            bench.inputs.room_c = 20.05F;  // not warm enough to end the demand by itself
            CHECK(bench.run(3600).decision.heating_limited);
            CHECK(bench.algorithm.result().decision.state == State::Idle);
        }
        CHECK((bench.algorithm.learned().trim_integral_k == 0.0F) == is_fixed);
    }
}

TEST_CASE("hybrid B73: a higher target keeps the trim") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        DemandBench bench(is_fixed ? hybrid_with({&Fixes::rise_keeps_trim}) : kHybridOriginal);
        bench.stage.set_trim_integral(2.0F, bench.settings);
        bench.run(11);
        const float before = bench.stage.demand_c();
        SUBCASE("4 K up") {
            bench.pass.in.target_c = 24.0F;
            bench.set_error(4.0F);
            bench.run(10);
            CHECK(bench.integral() == (is_fixed ? 2.0F : -8.0F));
            CHECK((bench.stage.demand_c() > before + 5.0F) == is_fixed);
        }
        SUBCASE("just more than 1 K up") {
            bench.pass.in.target_c = 21.25F;
            bench.set_error(1.25F);
            bench.run(10);
            CHECK((bench.integral() == 2.0F) == is_fixed);
        }
        SUBCASE("1 K up: the original keeps the trim too") {
            bench.pass.in.target_c = 21.0F;
            bench.set_error(1.0F);
            bench.run(10);
            CHECK(bench.integral() == 2.0F);
        }
        SUBCASE("2 K down: no jump of the demand") {
            bench.pass.in.target_c = 18.0F;
            bench.set_error(0.0F);
            bench.run(10);
            CHECK(bench.integral() > 3.0F);
            CHECK(bench.stage.demand_c() == near(before).epsilon(0.001));
        }
    }
}

TEST_CASE("hybrid B74: the integral of the fallback stands still when the one of the trim would") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        DemandBench bench(is_fixed ? hybrid_with({&Fixes::fallback_integral_holds}) : kHybridOriginal);
        bench.pass.in.outside_c = kNoValue;
        bench.set_error(0.5F);
        bench.run(1);
        const float before = bench.stage.demand_c();
        SUBCASE("hot water") {
            bench.pass.in.boiler.hot_water_active = true;
        }
        SUBCASE("pause after a short burn") {
            bench.limits.hold = true;
        }
        bench.run(1000);
        CHECK((bench.stage.demand_c() == before) == is_fixed);
        CHECK((bench.stage.demand_c() > before + 4.0F) == !is_fixed);
        bench.set_error(0.6F);  // the proportional part goes on
        bench.run(10);
        CHECK(bench.stage.demand_c() > before + 2.9F);
        bench.set_error(kNoValue);
        bench.run(10);
        CHECK_FALSE(known(bench.stage.demand_c()));
    }
}

/// The statistics alone. The time steps are as long as a test needs.
struct StatisticsBench {
    explicit StatisticsBench(const HybridDeviations& deviations) : statistics(deviations) { pass.dt_s = 1.0F; }
    void run(bool burns, int seconds) {
        pass.ch_burning = burns;
        for (int i = 0; i < seconds; ++i) {
            pass.in.now_ms = pass.in.now_ms + 1000;
            statistics.step(pass);
        }
    }
    void hot_water(int seconds) {
        pass.in.boiler.hot_water_active = true;
        run(false, seconds);
        pass.in.boiler.hot_water_active = false;
    }
    Statistics statistics;
    Pass pass = ot3::test::kNoPass;
};

TEST_CASE("hybrid B75: the values for 24 hours forget what is older") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        StatisticsBench bench(is_fixed ? hybrid_with({&Fixes::statistics_cover_24_hours}) : kHybridOriginal);
        const auto hours = [&bench](int number) {
            for (int i = 0; i < number; ++i) {
                bench.run(true, 120);
                bench.run(false, 3480);
            }
        };
        hours(10);
        CHECK(bench.statistics.starts() == 10);
        CHECK(bench.statistics.burn_minutes() == 20);
        hours(20);
        CHECK(bench.statistics.starts() == (is_fixed ? 24 : 30));
        CHECK(bench.statistics.burn_minutes() == (is_fixed ? 48 : 60));
        bench.pass.in.now_ms = bench.pass.in.now_ms + 22 * 3'600'000;  // not called for that time
        bench.run(false, 1);
        CHECK(bench.statistics.starts() == (is_fixed ? 1 : 30));
        bench.pass.in.now_ms = bench.pass.in.now_ms + 24 * 3'600'000;
        bench.run(false, 1);
        CHECK(bench.statistics.starts() == (is_fixed ? 0 : 30));
        hours(3);
        CHECK(bench.statistics.starts() == (is_fixed ? 3 : 33));
    }
}

TEST_CASE("hybrid B75: the sum of 24 hours stays at the highest number") {
    StatisticsBench bench(hybrid_with({&Fixes::statistics_cover_24_hours}));
    bench.pass.ch_burning = true;
    bench.pass.dt_s = 60.0F;
    for (int hour = 0; hour < 2; ++hour) {
        for (int i = 0; i < 40'000; ++i) {
            bench.statistics.step(bench.pass);
        }
        bench.pass.in.now_ms = bench.pass.in.now_ms + 3'600'000;
    }
    CHECK(bench.statistics.burn_minutes() == 65'535);
}

TEST_CASE("hybrid B75: a burn that hot water interrupts counts once") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        StatisticsBench bench(is_fixed ? hybrid_with({&Fixes::hot_water_does_not_split_burns}) : kHybridOriginal);
        bench.run(true, 100);
        bench.hot_water(60);
        SUBCASE("the burn goes on") {
            bench.run(true, 100);
            bench.run(false, 1);
            CHECK(bench.statistics.starts() == (is_fixed ? 1 : 2));
            CHECK(bench.statistics.mean_burn_s() == (is_fixed ? 200.0F : 100.0F));
            bench.run(true, 80);  // the time of the hot water belongs to the first burn only
            bench.run(false, 1);
            CHECK(bench.statistics.mean_burn_s() == Approx(is_fixed ? 198.0 : 99.67).epsilon(0.001));
        }
        SUBCASE("a long time of hot water does not count as burning") {
            bench.hot_water(3000);
            bench.run(true, 100);
            bench.run(false, 1);
            CHECK(bench.statistics.starts() == (is_fixed ? 1 : 2));
            CHECK(bench.statistics.mean_burn_s() == (is_fixed ? 200.0F : 100.0F));
        }
        SUBCASE("the burner goes out after the hot water") {
            bench.run(false, 1);
            CHECK(bench.statistics.mean_burn_s() == 100.0F);
            bench.run(true, 100);
            CHECK(bench.statistics.starts() == 2);
        }
    }
}

TEST_CASE("hybrid B77a: resetting forgets all learned values") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        Algorithm algorithm(Settings{}, is_fixed ? hybrid_with({&Fixes::reset_forgets_everything}) : kHybridOriginal);
        algorithm.restore({48.0F, 3.0F, 44.0F, 38.0F, 100.0F});
        algorithm.reset_learned();
        const LearnedValues left = algorithm.learned();
        CHECK_FALSE(known(left.design_flow_c));
        CHECK(left.trim_integral_k == 0.0F);
        CHECK(known(left.steady_flow_c) == !is_fixed);
        CHECK(known(left.lowest_flow_c) == !is_fixed);
        CHECK(left.demand_hours == (is_fixed ? 0.0F : 100.0F));
    }
}

TEST_CASE("hybrid B77b: editing the curve does not double the hours") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        Algorithm algorithm(Settings{}, is_fixed ? hybrid_with({&Fixes::restore_sets_hours}) : kHybridOriginal);
        algorithm.restore({48.0F, 3.0F, 44.0F, 38.0F, 30.0F});
        algorithm.forget_learned_flow();
        const LearnedValues left = algorithm.learned();
        CHECK_FALSE(known(left.design_flow_c));
        CHECK(left.trim_integral_k == 3.0F);
        CHECK(left.steady_flow_c == 44.0F);
        CHECK(left.lowest_flow_c == 38.0F);
        CHECK(left.demand_hours == (is_fixed ? 30.0F : 60.0F));
    }
}

TEST_CASE("hybrid B139: the assist raises the curve, and what forgets the learned flow ends it") {
    HybridBench bench({}, HybridDeviations{});
    bench.inputs.room_c = 17.0F;
    bench.inputs.outside_c = -5.0F;
    bench.run(100);
    const float before = bench.algorithm.result().curve_c;
    bench.run(3600);
    CHECK(bench.algorithm.result().reach_assist);
    CHECK(bench.algorithm.result().curve_c > before + 2.0F);
    CHECK_FALSE(known(bench.algorithm.learned().design_flow_c));
    SUBCASE("reset") {
        bench.algorithm.reset_learned();
    }
    SUBCASE("curve edited by hand") {
        bench.algorithm.forget_learned_flow();
    }
    SUBCASE("Hybrid does not decide in this pass") {
        bench.inputs.now_ms = bench.inputs.now_ms + 1000;
        bench.algorithm.skip(bench.inputs.now_ms);
    }
    bench.run(10);
    CHECK(bench.algorithm.result().curve_c == near(before).epsilon(0.001));
}

TEST_CASE("hybrid: the firmware has all fixes, a bench of the original none") {
    CHECK(sizeof(HybridDeviations) == 22);
    CHECK(HybridDeviations{}.hot_water_is_no_short_burn);
    CHECK_FALSE(kHybridOriginal.hot_water_is_no_short_burn);
}

}  // namespace
