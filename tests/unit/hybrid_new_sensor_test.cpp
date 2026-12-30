// F01, no. 6: another room sensor, and what Hybrid learns meanwhile.
#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>

#include "hybrid_bench.h"

namespace {

using namespace ot3::hybrid;
using ot3::test::HybridBench;
using ot3::test::near;
using Fixes = HybridDeviations;

constexpr float kRoomC = 19.6F;

Fixes without_pause() {
    Fixes fixes;
    fixes.learning_waits_after_new_sensor = false;
    return fixes;
}

/// Hybrid in a cold night that is 0.4 K too cold. The boiler burns steadily, so everything can be learned.
struct NightBench : HybridBench {
    explicit NightBench(const Fixes& fixes = {}) : HybridBench({}, fixes) {
        inputs.outside_c = 0.0F;
        inputs.room_c = kRoomC;
        inputs.boiler.flame = true;
        inputs.boiler.ch_active = true;
        inputs.boiler.modulation_percent = 25.0F;
        inputs.boiler.min_modulation_percent = 15.0F;
    }
    void live(int seconds) {
        for (int i = 0; i < seconds; ++i) {
            const float flow_c = algorithm.result().decision.flow_c;
            inputs.boiler.flow_c = flow_c;
            run();
        }
    }
    void hour(int number, int seconds = 3600) {
        inputs.hour = static_cast<std::int8_t>(number);
        live(seconds);
    }
    void take_another_sensor() { inputs.room_sensor = RoomSensorNumber(++sensor_); }
    float design_c() const { return algorithm.learned().design_flow_c; }

private:
    std::uint32_t sensor_ = 0;
};

TEST_CASE("F01: a value that jumps with another sensor teaches nothing in the middle of a burn") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        NightBench bench(is_fixed ? Fixes{} : without_pause());
        bench.hour(1);
        const LearnedValues before = bench.algorithm.learned();
        CHECK(known(before.steady_flow_c));
        CHECK(known(before.lowest_flow_c));
        bench.take_another_sensor();
        bench.inputs.room_c = kRoomC + 1.3F;
        bench.live(299);
        const LearnedValues after = bench.algorithm.learned();
        CHECK((after.steady_flow_c == before.steady_flow_c) == is_fixed);
        CHECK((after.lowest_flow_c == before.lowest_flow_c) == is_fixed);
        bench.inputs.room_c = kRoomC;
        bench.live(600);
        CHECK(bench.algorithm.learned().steady_flow_c != after.steady_flow_c);  // it goes on
    }
}

TEST_CASE("F01: with another sensor that says the same as much is learned as without") {
    NightBench alone;
    NightBench changed;
    for (NightBench* bench : {&alone, &changed}) {
        bench->hour(1, 5400);
        if (bench == &changed) {
            bench->take_another_sensor();
        }
        bench->hour(2, 5400);
        bench->hour(3, 1);
    }
    const LearnedValues expected = alone.algorithm.learned();
    const LearnedValues values = changed.algorithm.learned();
    CHECK(expected.design_flow_c == 56.0F);
    CHECK(values.design_flow_c == expected.design_flow_c);
    CHECK(values.trim_integral_k == expected.trim_integral_k);
    CHECK(values.demand_hours == expected.demand_hours);
    CHECK(values.steady_flow_c == near(expected.steady_flow_c).epsilon(0.001));
    CHECK(values.lowest_flow_c == near(expected.lowest_flow_c).epsilon(0.001));
}

/// The sensors take turns every minute, and one of them says 1.3 K more.
void take_turns(NightBench& bench, int minutes) {
    for (int minute = 0; minute < minutes; ++minute) {
        bench.take_another_sensor();
        bench.inputs.room_c = minute % 2 == 0 ? kRoomC : kRoomC + 1.3F;
        bench.live(60);
    }
    bench.inputs.room_c = kRoomC;
}

TEST_CASE("F01: sensors that take turns every minute do not spoil what the night has taught") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        NightBench bench(is_fixed ? Fixes{} : without_pause());
        bench.hour(1);
        take_turns(bench, 60);
        bench.hour(3, 1);
        CHECK(known(bench.design_c()) == is_fixed);
    }
}

TEST_CASE("F01: sensors that take turns every minute stop the learning only as long as they do") {
    NightBench bench;
    bench.inputs.hour = 1;
    take_turns(bench, 120);
    bench.hour(3, 1);
    CHECK_FALSE(known(bench.design_c()));
    CHECK_FALSE(known(bench.algorithm.learned().steady_flow_c));
    bench.hour(4, 7200);
    CHECK(known(bench.algorithm.learned().steady_flow_c));
    bench.hour(2, 60);
    bench.hour(3, 1);
    CHECK(bench.design_c() == 56.0F);
}

TEST_CASE("F01: with another sensor the reach assist waits 5 minutes and then for its 20") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        HybridBench bench({}, is_fixed ? Fixes{} : without_pause());
        bench.inputs.room_c = 17.0F;
        bench.inputs.outside_c = -5.0F;
        CHECK(bench.run(3600).reach_assist);
        bench.inputs.room_sensor = RoomSensorNumber(1);
        int seconds = 1;
        while (!bench.run().reach_assist && seconds < 7200) {
            ++seconds;
        }
        CHECK(seconds == (is_fixed ? 300 + 1200 + 1 : 1));
    }
}

}  // namespace
