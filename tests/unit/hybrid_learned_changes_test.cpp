// B185: learned values that are changed in the settings while Hybrid runs.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "hybrid_bench.h"

namespace {

using namespace ot3::hybrid;
using ot3::test::HybridBench;
using ot3::test::near;

constexpr LearnedValues kBefore{.design_flow_c = 58.0F,
                                .trim_integral_k = 2.5F,
                                .steady_flow_c = 47.0F,
                                .lowest_flow_c = 41.0F,
                                .demand_hours = 100.0F};

HybridDeviations as_before_b185() {
    HybridDeviations fixes;
    fixes.learned_values_follow_settings = false;
    return fixes;
}

void check_same(const LearnedValues& values, const LearnedValues& expected) {
    const auto same = [](float value, float wanted) { return known(wanted) ? value == wanted : !known(value); };
    CHECK(same(values.design_flow_c, expected.design_flow_c));
    CHECK(same(values.trim_integral_k, expected.trim_integral_k));
    CHECK(same(values.steady_flow_c, expected.steady_flow_c));
    CHECK(same(values.lowest_flow_c, expected.lowest_flow_c));
    CHECK(same(values.demand_hours, expected.demand_hours));
}

TEST_CASE("hybrid B185: each learned value follows its setting, and the others stay") {
    struct Change {
        std::string name;
        LearnedChanges changes;
        LearnedValues after;
    };
    const auto with = [](auto change) {
        LearnedValues values = kBefore;
        change(values);
        return values;
    };
    const std::vector<Change> changes{
        {"nothing", {}, kBefore},
        {"curve", {.design_flow_c = 62.0F}, with([](LearnedValues& v) { v.design_flow_c = 62.0F; })},
        {"no curve", {.design_flow_c = kNoValue}, with([](LearnedValues& v) { v.design_flow_c = kNoValue; })},
        {"steady flow", {.steady_flow_c = 50.0F}, with([](LearnedValues& v) { v.steady_flow_c = 50.0F; })},
        {"no steady flow", {.steady_flow_c = kNoValue}, with([](LearnedValues& v) { v.steady_flow_c = kNoValue; })},
        {"lowest flow", {.lowest_flow_c = 38.0F}, with([](LearnedValues& v) { v.lowest_flow_c = 38.0F; })},
        {"no lowest flow", {.lowest_flow_c = kNoValue}, with([](LearnedValues& v) { v.lowest_flow_c = kNoValue; })},
        {"lowest flow of 30", {.lowest_flow_c = 30.0F}, with([](LearnedValues& v) { v.lowest_flow_c = kNoValue; })},
        {"hours", {.demand_hours = 12.0F}, with([](LearnedValues& v) { v.demand_hours = 12.0F; })},
        {"no hours", {.demand_hours = 0.0F}, with([](LearnedValues& v) { v.demand_hours = 0.0F; })},
        {"a million hours", {.demand_hours = 1.0e6F}, with([](LearnedValues& v) { v.demand_hours = 0.0F; })},
    };
    for (const Change& change : changes) {
        CAPTURE(change.name);
        Algorithm algorithm(Settings{});
        algorithm.restore(kBefore);
        algorithm.take_over(change.changes);
        check_same(algorithm.learned(), change.after);

        Algorithm restarted(Settings{});  // with what the settings hold now
        restarted.restore(change.after);
        check_same(algorithm.learned(), restarted.learned());

        Algorithm original(Settings{}, as_before_b185());
        original.restore(kBefore);
        original.take_over(change.changes);
        check_same(original.learned(), kBefore);
    }
}

TEST_CASE("hybrid B185: of two changes one after the other the later one wins, value by value") {
    const LearnedChanges earlier{.design_flow_c = 62.0F, .steady_flow_c = 50.0F};
    CHECK(has_any(earlier));
    CHECK_FALSE(has_any({}));
    const LearnedChanges changes = joined(earlier, {.steady_flow_c = 51.0F, .demand_hours = 3.0F});
    CHECK(changes.design_flow_c == 62.0F);
    CHECK(changes.steady_flow_c == 51.0F);
    CHECK_FALSE(changes.lowest_flow_c.has_value());
    CHECK(changes.demand_hours == 3.0F);
    CHECK(has_any({.lowest_flow_c = 40.0F}));
    CHECK(has_any({.demand_hours = 0.0F}));
}

/// Hybrid in the middle of a burn, 0.5 K too cold.
struct BurnBench : HybridBench {
    BurnBench() : HybridBench({}, HybridDeviations{}) {
        algorithm.restore(kBefore);
        inputs.room_c = 19.5F;
        inputs.boiler.flame = true;
        inputs.boiler.ch_active = true;
        for (int i = 0; i < 3600; ++i) {
            inputs.boiler.flow_c = run().decision.flow_c;
        }
        CHECK(algorithm.result().decision.state == State::Demand);
    }
    float flow_c() const { return algorithm.result().decision.flow_c; }
};

TEST_CASE("hybrid B185: in the middle of a burn the setpoint moves with the ramp only") {
    const float steady_c = BurnBench().flow_c();
    struct Change {
        LearnedChanges changes;
        float fastest_rise_k;  ///< per second
    };
    for (const Change& change : {
             Change{{.design_flow_c = 75.0F}, 1.5F / 60},
             Change{{.design_flow_c = kNoValue}, 1.5F / 60},
             Change{{.design_flow_c = 35.0F}, 1.5F / 60},
             Change{{.design_flow_c = 75.0F, .demand_hours = 0.0F}, 1.0F / 60},
             Change{{.steady_flow_c = kNoValue, .lowest_flow_c = kNoValue}, 1.5F / 60},
         }) {
        CAPTURE(change.changes.design_flow_c.value_or(0.0F));
        BurnBench bench;
        bench.algorithm.take_over(change.changes);
        float last_c = bench.flow_c();
        for (int i = 0; i < 1200; ++i) {
            bench.inputs.boiler.flow_c = last_c;
            const float flow_c = bench.run().decision.flow_c;
            CHECK(bench.algorithm.result().decision.state == State::Demand);
            CHECK(flow_c - last_c <= change.fastest_rise_k + 0.0001F);
            CHECK(last_c - flow_c <= 3 * change.fastest_rise_k + 0.0001F);
            last_c = flow_c;
        }
        if (change.changes.design_flow_c == 75.0F) {
            CHECK(last_c > steady_c + 5.0F);
        }
    }
}

TEST_CASE("hybrid B185: a restored curve ends what the reach assist has added") {
    HybridBench bench({}, HybridDeviations{});
    bench.inputs.room_c = 17.0F;
    bench.inputs.outside_c = -5.0F;
    CHECK(bench.run(3600).reach_assist);
    const float raised_c = bench.algorithm.result().curve_c;
    bench.algorithm.take_over({.design_flow_c = 55.0F});  // as set, without the addition
    bench.run(10);
    CHECK(bench.algorithm.result().curve_c < raised_c - 1.0F);
}

}  // namespace
