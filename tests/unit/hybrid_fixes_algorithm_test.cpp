#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "hybrid_bench.h"

namespace {

using namespace ot3::hybrid;
using ot3::test::hybrid_with;
using ot3::test::HybridBench;
using ot3::test::kHybridOriginal;
using ot3::test::near;

/// A room that stays 3 K too cold, until the reach assist has raised the curve for a while.
struct AssistBench : HybridBench {
    AssistBench() : HybridBench({}, HybridDeviations{}) {
        inputs.room_c = 17.0F;
        inputs.outside_c = -5.0F;
        run(3600);
        CHECK(algorithm.result().reach_assist);
    }
    float demand_c() const { return algorithm.result().curve_c + algorithm.result().trim_k; }
};

TEST_CASE("hybrid B139: a lower target during the assist does not make the demand jump") {
    AssistBench bench;
    bench.inputs.room_c = 19.5F;  // the addition stays
    bench.algorithm.set_trim_integral(-4.0F);
    bench.run(10);
    const float before = bench.demand_c();
    bench.inputs.target_c = 18.0F;
    bench.run(10);
    CHECK(bench.demand_c() == near(before).epsilon(0.01));  // the gain of the trim follows the curve a little
}

TEST_CASE("hybrid B139: after a new target the assist waits for 30 minutes and then for its 20") {
    AssistBench bench;
    bench.inputs.target_c = 20.6F;
    int seconds = 1;
    while (!bench.run().reach_assist && seconds < 7200) {
        ++seconds;
    }
    CHECK(seconds == 1800 + 1200 + 1);
}

/// Something that happens to a house without the room being colder than wanted at the end.
struct Story {
    std::string name;
    void (*happens)(HybridBench&);
    bool stops_at_zero;
};

void live_with(HybridBench& bench, float target_c, float room_c, int seconds = 60) {
    bench.inputs.target_c = target_c;
    bench.inputs.room_c = room_c;
    bench.run(seconds);
}

/// 15 hours in a room that is 0.8 K too warm, so that nothing is requested.
float integral_after_idling(HybridBench& bench, float integral_k) {
    constexpr std::uint32_t kStepMs = 10'000;
    constexpr int kSteps = 5400;
    bench.inputs.room_c = bench.inputs.target_c + 0.8F;
    bench.run(1900);  // the 30 minutes after a new target are over, and so is a demand of the time before
    bench.algorithm.set_trim_integral(integral_k);
    for (int i = 0; i < kSteps; ++i) {
        bench.inputs.now_ms = bench.inputs.now_ms + kStepMs;
        bench.algorithm.step(bench.inputs);
    }
    CHECK(bench.algorithm.result().decision.state == State::Idle);
    return bench.algorithm.learned().trim_integral_k;
}

TEST_CASE("hybrid B72: when the trim of an idle house stops at 0, and when it falls as in the original") {
    const std::vector<Story> stories{
        {"after a start", [](HybridBench&) {}, true},
        {"the room was once as cold as wanted", [](HybridBench& bench) { live_with(bench, 20.0F, 20.0F); }, false},
        {"a lower target",
         [](HybridBench& bench) {
             live_with(bench, 20.0F, 19.8F);
             live_with(bench, 19.4F, 19.8F);
         },
         true},
        {"a target that is lower by 0.5 K only",
         [](HybridBench& bench) {
             live_with(bench, 20.0F, 19.8F);
             live_with(bench, 19.5F, 19.8F);
         },
         false},
        {"a lower target that the room has reached",
         [](HybridBench& bench) {
             live_with(bench, 20.0F, 19.8F);
             live_with(bench, 18.0F, 19.8F);
             live_with(bench, 18.0F, 18.0F);
         },
         false},
        {"a lower target, then a higher one",
         [](HybridBench& bench) {
             live_with(bench, 20.0F, 19.8F);
             live_with(bench, 18.0F, 19.8F);
             live_with(bench, 18.75F, 19.8F);
         },
         false},
        {"too warm outside to heat",
         [](HybridBench& bench) {
             bench.inputs.outside_c = 19.0F;
             live_with(bench, 20.0F, 19.8F);
         },
         true},
    };
    for (const Story& story : stories) {
        for (const bool is_fixed : {false, true}) {
            CAPTURE(story.name);
            CAPTURE(is_fixed);
            const auto left_of = [&](float integral_k) {
                HybridBench bench(
                    {}, is_fixed ? hybrid_with({&HybridDeviations::trim_waits_without_request}) : kHybridOriginal);
                story.happens(bench);
                return integral_after_idling(bench, integral_k);
            };
            const bool stops = is_fixed && story.stops_at_zero;
            CHECK((left_of(5.0F) == 0.0F) == stops);
            CHECK((left_of(0.0F) == 0.0F) == stops);
            CHECK((left_of(-3.0F) == -3.0F) == stops);
            CHECK((left_of(5.0F) < -1.0F) == !stops);
            CHECK((left_of(-3.0F) < -4.0F) == !stops);
        }
    }
}

}  // namespace
