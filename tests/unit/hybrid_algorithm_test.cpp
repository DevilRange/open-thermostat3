#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>

#include "hybrid_bench.h"

namespace {

using namespace ot3::hybrid;
using doctest::Approx;
using ot3::test::HybridBench;
using ot3::test::near;

TEST_CASE("hybrid: the result before the first call") {
    const Algorithm algorithm(Settings{}, ot3::test::kHybridOriginal);
    const Result& result = algorithm.result();
    CHECK(result.decision.flow_c == kFlowOffC);
    CHECK_FALSE(result.decision.heat);
    CHECK(result.decision.state == State::Idle);
    CHECK(result.decision.degree_minutes == 0.0F);
    CHECK_FALSE(known(result.decision.duty_percent));
    CHECK_FALSE(known(result.curve_c));
    CHECK(result.trim_k == 0.0F);
    CHECK_FALSE(result.on_fallback);
    CHECK(algorithm.learned().demand_hours == 0.0F);
}

TEST_CASE("hybrid: the first call gives a complete result") {
    HybridBench bench;
    const Result& result = bench.run();
    CHECK(result.decision.state == State::Demand);
    CHECK(result.decision.heat);
    CHECK(result.curve_c > 40.0F);
    CHECK(result.trim_k > 0.0F);
    CHECK(result.outside_now_c == 5.0F);
    CHECK(result.outside_mean_c == 5.0F);
    CHECK_FALSE(result.on_fallback);
}

TEST_CASE("hybrid: a call without elapsed time changes nothing, a long gap counts as 10 s") {
    HybridBench bench;
    bench.run();
    const float minutes = bench.algorithm.result().decision.degree_minutes;
    CHECK(minutes < 0.0F);
    bench.inputs.room_c = 30.0F;
    CHECK(bench.algorithm.step(bench.inputs).decision.degree_minutes == minutes);
    bench.inputs.room_c = 19.8F;
    bench.inputs.now_ms = bench.inputs.now_ms + 100'000;
    CHECK(bench.algorithm.step(bench.inputs).decision.degree_minutes == near(11 * minutes).epsilon(0.05));
}

TEST_CASE("hybrid: goes on across the wrap of the counter") {
    HybridBench bench;
    HybridBench late;
    late.inputs.now_ms = 0xFFFF'FFFFU - 300'000U;
    for (int i = 0; i < 600; ++i) {
        bench.inputs.boiler.flame = late.inputs.boiler.flame = i % 100 > 50;
        bench.inputs.boiler.ch_active = late.inputs.boiler.ch_active = true;
        REQUIRE(bench.run().decision.flow_c == late.run().decision.flow_c);
        REQUIRE(bench.algorithm.result().decision.state == late.algorithm.result().decision.state);
    }
}

TEST_CASE("hybrid: without an outside temperature the fallback works") {
    HybridBench bench;
    bench.inputs.outside_c = kNoValue;
    CHECK(bench.run().on_fallback);
    CHECK(bench.algorithm.result().decision.heat);
    CHECK_FALSE(known(bench.algorithm.result().curve_c));
    CHECK_FALSE(known(bench.algorithm.result().outside_now_c));
}

TEST_CASE("hybrid: hot water is no burn for the heating") {
    HybridBench bench;
    bench.inputs.boiler.flame = true;
    bench.inputs.boiler.ch_active = true;
    SUBCASE("heating") {
        bench.run(10);
        CHECK(bench.algorithm.statistics().starts() == 1);
        CHECK(bench.algorithm.result().decision.state == State::BurnHold);
        bench.inputs.boiler.hot_water_active = true;
        CHECK(bench.run().decision.state == State::OffLock);  // spec 04, H1
        return;
    }
    SUBCASE("hot water") {
        bench.inputs.boiler.hot_water_active = true;
    }
    SUBCASE("no flame") {
        bench.inputs.boiler.flame = false;
    }
    SUBCASE("CH not active") {
        bench.inputs.boiler.ch_active = false;
    }
    bench.run(10);
    CHECK(bench.algorithm.statistics().starts() == 0);
}

TEST_CASE("hybrid: a room exactly at the new target does not coast, also after frost protection") {
    HybridBench bench;
    bench.inputs.target_c = 8.0F;
    bench.inputs.room_c = 5.0F;
    CHECK(bench.run().decision.state == State::Frost);
    bench.inputs.room_c = 7.0F;
    bench.inputs.target_c = 7.0F;
    CHECK(bench.run().decision.state == State::Frost);
    bench.inputs.room_c = 7.5F;
    CHECK(bench.run().decision.state == State::Idle);
    CHECK_FALSE(bench.algorithm.result().decision.coasting);
}

TEST_CASE("hybrid: a stored integral that is not known counts as 0") {
    HybridBench bench;
    bench.inputs.room_c = 20.0F;
    bench.inputs.target_c = 20.5F;
    LearnedValues stored;
    stored.trim_integral_k = kNoValue;
    SUBCASE("restored with the learned values") {
        bench.algorithm.restore(stored);
    }
    SUBCASE("set alone") {
        bench.algorithm.set_trim_integral(kNoValue);
    }
    CHECK(bench.algorithm.learned().trim_integral_k == 0.0F);
    CHECK(bench.run().decision.heat);
}

TEST_CASE("hybrid: the setpoint for the caller is 10 without heat") {
    Decision decision;
    decision.flow_c = 45.0F;
    CHECK(flow_setpoint(decision) == kFlowOffC);
    decision.flow_c = kNoValue;
    CHECK(flow_setpoint(decision) == kFlowOffC);
    decision = {45.0F, true};
    CHECK(flow_setpoint(decision) == 45.0F);
}

TEST_CASE("hybrid: quick setback") {
    HybridBench bench;
    bench.inputs.target_c = 21.0F;
    bench.inputs.room_c = 21.0F;
    bench.run();
    bench.inputs.target_c = 20.0F;
    bool coasts = true;
    SUBCASE("1 K down in a room that is warmer") {}
    SUBCASE("setting off") {
        bench.settings.quick_setback = false;
        bench.algorithm.apply(bench.settings);
        coasts = false;
    }
    SUBCASE("the room is not warmer") {
        bench.inputs.room_c = 20.0F;
        coasts = false;
    }
    SUBCASE("less than 1 K") {
        bench.inputs.target_c = 20.1F;
        coasts = false;
    }
    CHECK(bench.run().decision.coasting == coasts);
}

/// The room falls by `step_k` every 10 s while the boiler heats.
void cool_down(HybridBench& bench, float step_k, int times) {
    for (int i = 0; i < times; ++i) {
        bench.inputs.room_c -= step_k;
        bench.run(10);
    }
}

TEST_CASE("hybrid window: three fast drops in a row stop the heat for 30 minutes") {
    HybridBench bench;
    bench.inputs.boiler.ch_active = true;
    bench.run(10);
    cool_down(bench, 0.04F, 2);
    CHECK_FALSE(bench.algorithm.result().window_open);
    cool_down(bench, 0.04F, 1);
    CHECK(bench.algorithm.result().window_open);
    CHECK(bench.algorithm.result().decision.state == State::Idle);
    SUBCASE("30 minutes") {
        CHECK(bench.run(1780).window_open);
        CHECK_FALSE(bench.run(11).window_open);
        CHECK(bench.algorithm.result().decision.state == State::Demand);
    }
    SUBCASE("until the room gets warmer") {
        cool_down(bench, 0.004F, 1);  // slowly: still open
        CHECK(bench.algorithm.result().window_open);
        cool_down(bench, -0.001F, 1);
        CHECK_FALSE(bench.algorithm.result().window_open);
    }
    SUBCASE("frost protection still works") {
        bench.inputs.room_c = 5.0F;
        CHECK(bench.run().decision.state == State::Frost);
    }
}

TEST_CASE("hybrid window: what is no open window") {
    HybridBench bench;
    bench.inputs.boiler.ch_active = true;
    bench.run(10);
    SUBCASE("drops that are too small together") {
        cool_down(bench, 0.0321F, 3);
    }
    SUBCASE("slow") {
        cool_down(bench, 0.0066F, 60);
    }
    SUBCASE("a slow drop in between") {
        cool_down(bench, 0.04F, 2);
        cool_down(bench, 0.004F, 1);
        cool_down(bench, 0.04F, 2);
    }
    SUBCASE("the boiler does not heat") {
        cool_down(bench, 0.04F, 2);
        bench.inputs.boiler.ch_active = false;
        cool_down(bench, 0.04F, 1);
        bench.inputs.boiler.ch_active = true;
        cool_down(bench, 0.04F, 2);
    }
    SUBCASE("heating is off") {
        bench.inputs.heating_enabled = false;
        cool_down(bench, 0.04F, 6);
    }
    SUBCASE("more than 2 minutes between the drops") {
        cool_down(bench, 0.04F, 2);
        bench.run(121);
        cool_down(bench, 0.04F, 2);
    }
    SUBCASE("faster than every 5 seconds: one drop") {
        bench.run(5);
        for (int i = 0; i < 4; ++i) {
            bench.inputs.room_c -= 0.1F;
            bench.run();
        }
    }
    SUBCASE("no room temperature") {
        cool_down(bench, 0.04F, 2);
        bench.inputs.room_c = kNoValue;
        bench.run(5);
    }
    CHECK_FALSE(bench.algorithm.result().window_open);
}

TEST_CASE("hybrid: learned values, plausible ones are taken and given back") {
    Algorithm algorithm(Settings{}, ot3::test::kHybridOriginal);
    algorithm.restore({48.0F, 3.0F, 44.0F, 38.0F, 12.0F});
    algorithm.restore({50.0F, 9.0F, kNoValue, 30.0F, 5.0F});
    LearnedValues learned = algorithm.learned();
    CHECK(learned.design_flow_c == 50.0F);
    CHECK(learned.trim_integral_k == 8.0F);
    CHECK(learned.steady_flow_c == 44.0F);
    CHECK(learned.lowest_flow_c == 38.0F);
    CHECK(learned.demand_hours == 17.0F);  // added
    algorithm.restore({50.0F, 0.0F, kNoValue, 90.0F, 1'000'000.0F});
    algorithm.restore({50.0F, 0.0F, kNoValue, kNoValue, -1.0F});
    CHECK(algorithm.learned().lowest_flow_c == 38.0F);
    CHECK(algorithm.learned().demand_hours == 17.0F);
    algorithm.set_lowest_flow(41.0F);
    algorithm.set_trim_integral(-9.0F);
    CHECK(algorithm.learned().lowest_flow_c == 41.0F);
    CHECK(algorithm.learned().trim_integral_k == -8.0F);
    algorithm.reset_learned();
    learned = algorithm.learned();
    CHECK_FALSE(known(learned.design_flow_c));
    CHECK(learned.trim_integral_k == 0.0F);
    CHECK(learned.steady_flow_c == 44.0F);  // stays: spec 04b, S6
}

TEST_CASE("hybrid: new settings act at once and keep the state") {
    HybridBench bench;
    bench.run(100);
    const float minutes = bench.algorithm.result().decision.degree_minutes;
    bench.settings.ch_max_c = 25.0F;
    bench.settings.min_burn_s = 0;
    bench.algorithm.apply(bench.settings);
    bench.inputs.boiler.flame = true;
    bench.inputs.boiler.ch_active = true;
    bench.inputs.boiler.flow_c = 25.0F;
    CHECK(minutes < 0.0F);
    CHECK(bench.run(300).decision.flow_c == 25.0F);
}

TEST_CASE("hybrid statistics: burns, minutes, cool return, room error") {
    HybridBench bench;
    const Statistics& statistics = bench.algorithm.statistics();
    CHECK_FALSE(known(statistics.room_error_k()));
    bench.inputs.room_c = 19.0F;
    bench.inputs.boiler.ch_active = true;
    for (int i = 0; i < 2; ++i) {
        bench.inputs.boiler.flame = true;
        bench.inputs.boiler.return_c = i == 0 ? 54.0F : 53.9F;
        bench.run(90);
        CHECK(statistics.cool_return_percent() ==
              Approx(i == 0 ? 0.0 : 100.0 * (1.0 - std::pow(59.0 / 60.0, 90))).epsilon(0.001));
        bench.inputs.boiler.flame = false;
        bench.run(10);
    }
    bench.inputs.boiler.flame = true;
    bench.inputs.boiler.return_c = kNoValue;
    bench.run(30);
    bench.inputs.boiler.flame = false;
    bench.run(10);
    CHECK(statistics.starts() == 3);
    CHECK(statistics.burn_minutes() == 3);  // 90 + 90 + 30 s
    CHECK(statistics.mean_burn_s() == Approx(90.0 - 60.0 / 60.0));
    CHECK(statistics.room_error_k() == Approx(1.0));
}

}  // namespace
