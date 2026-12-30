#include "ot3/hybrid_demand.h"

#include <doctest/doctest.h>

#include <cstdint>

#include "hybrid_bench.h"
#include "nothing_known.h"
#include "ot3/hybrid_curve.h"
#include "ot3/hybrid_fallback.h"
#include "ot3/hybrid_outside.h"
#include "ot3/hybrid_trim.h"

namespace {

using namespace ot3::hybrid;
using doctest::Approx;
using ot3::test::near;

constexpr std::uint32_t kFourHoursMs = 14'400'000;

TEST_CASE("hybrid outside: the filter is valid for 4 hours after the last value") {
    const Settings settings;
    OutsideFilter outside(ot3::test::kHybridOriginal);
    CHECK_FALSE(outside.valid(1000));
    outside.update(1000, kNoValue, 1.0F, settings);
    CHECK_FALSE(outside.valid(1000));
    outside.update(1000, 5.0F, 1.0F, settings);
    CHECK(outside.valid(1000 + kFourHoursMs));
    CHECK_FALSE(outside.valid(1001 + kFourHoursMs));
    CHECK(outside.current_c() == 5.0F);
    CHECK(outside.mean_c() == 5.0F);
}

TEST_CASE("hybrid outside: short filter with compensated lag, long filter") {
    Settings settings;
    settings.outside_filter_h = 0.5F;  // 1800 s
    settings.building_time_constant_h = 10.0F;
    OutsideFilter outside(ot3::test::kHybridOriginal);
    outside.update(1000, 0.0F, 1.0F, settings);
    outside.update(11000, 18.0F, 10.0F, settings);
    // first stage 0.1, second 0.1 * 10 / 1800
    CHECK(outside.current_c() == Approx(2 * 0.1 - 0.1 / 180));
    CHECK(outside.mean_c() == Approx(18.0 * 10 / 36000));
    settings.outside_filter_h = 0.0F;  // shortest time constant: 1 s
    outside.update(12000, 18.0F, 1.0F, settings);
    CHECK(outside.current_c() == 18.0F);
    CHECK(OutsideFilter(7.0F, 6.0F).current_c() == 8.0F);
}

TEST_CASE("hybrid curve: the vendor's example and its limits") {
    CHECK(flow_curve({21.0F, -10.0F, 60.0F, 1.3F}) == 60.0F);
    CHECK(flow_curve({21.0F, 5.0F, 60.0F, 1.3F}) == Approx(44.45).epsilon(0.001));
    CHECK(flow_curve({21.0F, 25.0F, 60.0F, 1.3F}) == 21.0F);                    // warmer than the room
    CHECK(flow_curve({21.0F, -100.0F, 60.0F, 1.0F}) == Approx(21 + 39 * 1.2));  // load is limited
    CHECK(flow_curve({21.0F, -10.0F, 20.0F, 1.3F}) == 26.0F);                   // at least 5 K above the target
    CHECK(flow_curve({-20.0F, -20.6F, 0.0F, 1.0F}) == Approx(-8.0));  // the difference to -10 counts as at least 1
    CHECK(flow_curve({21.0F, 5.0F, 60.0F, 0.5F}) == flow_curve({21.0F, 5.0F, 60.0F, 1.25F}));
    CHECK(flow_curve({21.0F, 5.0F, 60.0F, 0.6F}) != flow_curve({21.0F, 5.0F, 60.0F, 1.25F}));
    CHECK_FALSE(known(flow_curve({kNoValue, 5.0F, 60.0F, 1.3F})));
    CHECK_FALSE(known(flow_curve({21.0F, kNoValue, 60.0F, 1.3F})));
}

constexpr TrimTuning kTuning{8.0F, 2.5F, 0.0F};

TrimInput trim_input(float error_k) {
    return {error_k, 44.0F, 20.0F, kNoValue, 10.0F, IntegralMoves::Both};  // gain 24 * 2.5 / 20 = 3
}

TEST_CASE("hybrid trim: proportional part, deadband and gain") {
    Trim trim;
    TrimInput input = trim_input(1.0F);
    input.moves = IntegralMoves::None;
    CHECK(trim.update(input, kTuning) == Approx(3.0));
    input.error_k = 0.3F;
    CHECK(trim.update(input, kTuning) == Approx(0.09));
    input.error_k = -0.31F;
    CHECK(trim.update(input, kTuning) == Approx(-0.93));
    input.error_k = 5.0F;
    CHECK(trim.update(input, kTuning) == 8.0F);
    input.curve_c = 20.0F;
    CHECK(trim.update(input, kTuning) == 5.0F);  // smallest gain
    input.curve_c = 120.0F;
    input.error_k = 1.0F;
    CHECK(trim.update(input, kTuning) == 6.0F);  // largest gain
    CHECK(trim.state().integral_k == 0.0F);
}

TEST_CASE("hybrid trim: the integral builds up slowly and unwinds 2.5 times as fast") {
    Trim trim;
    CHECK(trim.update(trim_input(1.0F), kTuning) == Approx(3.005));
    CHECK(trim.state().integral_k == Approx(0.005));
    (void)trim.update(trim_input(-0.2F), kTuning);
    CHECK(trim.state().integral_k == Approx(0.005 - 0.0025));
    trim = Trim({-1.0F, 3.0F, 0.0F, 0.0F});
    (void)trim.update(trim_input(0.2F), kTuning);
    CHECK(trim.state().integral_k == Approx(-1.0 + 0.0025));
    (void)trim.update(trim_input(-1.0F), kTuning);
    CHECK(trim.state().integral_k == Approx(-1.0 + 0.0025 - 0.005));
}

TEST_CASE("hybrid trim: no integration above 1.5 K error or on hold, limits, unknown error") {
    Trim trim;
    (void)trim.update(trim_input(1.51F), kTuning);
    CHECK(trim.state().integral_k == 0.0F);
    (void)trim.update(trim_input(1.5F), kTuning);
    CHECK(trim.state().integral_k > 0.0F);
    trim.set_integral(20.0F, 8.0F);
    CHECK(trim.state().integral_k == 8.0F);
    CHECK(trim.update(trim_input(kNoValue), {6.0F, 2.5F, 0.0F}) == 6.0F);
    CHECK(trim.state().integral_k == 8.0F);
    trim.apply_limit(5.0F);
    CHECK(trim.state().integral_k == 5.0F);
    trim.set_integral(-20.0F, 8.0F);
    CHECK(trim.state().integral_k == -8.0F);
}

TEST_CASE("hybrid trim: preset without a jump") {
    Trim trim;
    (void)trim.update(trim_input(1.0F), kTuning);
    trim.preset(4.0F, 1.0F, 8.0F);
    CHECK(trim.state().integral_k == Approx(1.0));  // 4 - 3 * 1
    trim.preset(4.0F, kNoValue, 8.0F);
    CHECK(trim.state().integral_k == Approx(4.0));
}

TEST_CASE("hybrid trim: the part for the rate of change, not used by the original's settings") {
    constexpr TrimTuning kWithRate{8.0F, 2.5F, 300.0F};
    TrimInput input = trim_input(0.5F);
    input.moves = IntegralMoves::None;
    input.room_rate_k_per_s = 0.001F;
    Trim trim;
    CHECK(trim.update(input, kWithRate) == Approx(1.5 - 300 * 0.6 * 0.8 * 0.001));
    input.error_k = 0.3F;
    CHECK(trim.update(input, kWithRate) == Approx(0.09));
    input.error_k = 0.5F;
    input.room_rate_k_per_s = kNoValue;
    CHECK(trim.update(input, kWithRate) == Approx(1.5));
    trim.preset(0.0F, 0.0F, 8.0F);
    CHECK(trim.state().rate_first == 0.0F);
    CHECK(trim.state().rate_second == 0.0F);
}

TEST_CASE("hybrid fallback: PI within its limits") {
    constexpr FallbackTuning kPi{10.0F, 0.01F, 60.0F};
    CHECK(FallbackPi().integral_c() == 30.0F);
    FallbackPi fallback(30.0F);
    CHECK(fallback.update(1.0F, 10.0F, kPi) == Approx(40.1));
    CHECK(fallback.integral_c() == Approx(30.1));
    CHECK(fallback.update(kNoValue, 10.0F, kPi) == 10.0F);
    CHECK(fallback.integral_c() == Approx(30.1));
    CHECK(fallback.update(5.0F, 10000.0F, kPi) == 60.0F);
    CHECK(fallback.integral_c() == 60.0F);
    CHECK(fallback.update(-9.0F, 10000.0F, kPi) == 10.0F);
    fallback.preset(40.0F, 1.0F, kPi);
    CHECK(fallback.integral_c() == Approx(30.0));
    fallback.preset(kNoValue, 1.0F, kPi);
    CHECK(fallback.integral_c() == Approx(30.0));
    fallback.preset(40.0F, kNoValue, kPi);
    CHECK(fallback.integral_c() == Approx(40.0));
    fallback.apply_limit({10.0F, 0.01F, 35.0F});
    CHECK(fallback.integral_c() == 35.0F);
}

TEST_CASE("hybrid fallback: unusable settings are replaced") {
    Settings settings;
    settings.ch_max_c = 55.0F;
    CHECK(fallback_tuning(settings).kp == 30.0F);
    CHECK(fallback_tuning(settings).ki == 0.01F);
    CHECK(fallback_tuning(settings).max_flow_c == 55.0F);
    settings.fallback_kp = 0.0F;
    settings.fallback_ki = 0.0F;
    settings.ch_max_c = 30.0F;
    CHECK(fallback_tuning(settings).kp == 10.0F);
    CHECK(fallback_tuning(settings).ki == 0.003F);
    CHECK(fallback_tuning(settings).max_flow_c == 80.0F);
}

/// The demand stage as the algorithm calls it.
struct DemandBench {
    explicit DemandBench(const HybridDeviations& deviations = ot3::test::kHybridOriginal) : stage(deviations) {
        pass.in.target_c = 20.0F;
        pass.in.outside_c = 5.0F;
        pass.dt_s = 1.0F;
        set_room(19.8F);
    }
    void set_room(float room_c) {
        pass.in.room_c = room_c;
        pass.error_k = pass.in.target_c - room_c;
    }
    float run(int seconds = 1) {
        float change = 0.0F;
        for (int i = 0; i < seconds; ++i) {
            pass.in.now_ms = pass.in.now_ms + 1000;
            stage.follow_outside(pass, settings);
            change = stage.follow_target(pass, settings, settings.flow_at_design_c);
            stage.step(pass, settings, settings.flow_at_design_c, limits);
        }
        return change;
    }
    Settings settings;
    DemandStage stage;
    Pass pass = ot3::test::kNoPass;
    DemandLimits limits;
};

TEST_CASE("hybrid demand: works in the first call and then every 10 seconds") {
    DemandBench bench;
    bench.run();
    const float first = bench.stage.demand_c();
    CHECK(first == near(bench.stage.curve_c() + bench.stage.trim_k()));
    bench.set_room(19.0F);
    bench.run(9);
    CHECK(bench.stage.demand_c() == first);
    bench.run();
    CHECK(bench.stage.demand_c() > first + 2.0F);
}

TEST_CASE("hybrid demand: the trim stands still for hot water, a failed sensor, the governor and after a new target") {
    DemandBench bench;
    bench.run();
    const float before = bench.stage.trim_integral_k();
    SUBCASE("hot water") {
        bench.pass.in.boiler.hot_water_active = true;
    }
    SUBCASE("sensor") {
        bench.pass.in.sensor_failed = true;
    }
    SUBCASE("governor") {
        bench.limits.hold = true;
    }
    SUBCASE("room unknown") {
        bench.set_room(kNoValue);
    }
    SUBCASE("target changed") {
        bench.pass.in.target_c = 20.6F;
        bench.set_room(20.0F);
        CHECK(bench.run() == Approx(0.6));
        bench.run(1798);
        CHECK(bench.stage.trim_integral_k() == before);
        CHECK(bench.stage.target_changed_recently(bench.pass.in.now_ms));
        bench.run(12);
        CHECK_FALSE(bench.stage.target_changed_recently(bench.pass.in.now_ms));
        CHECK(bench.stage.trim_integral_k() > before);
        return;
    }
    bench.run(60);
    CHECK(bench.stage.trim_integral_k() == before);
    CHECK(known(bench.stage.demand_c()));
}

TEST_CASE("hybrid demand: a small change of the target counts as none, an unknown target is skipped") {
    DemandBench bench;
    bench.run();
    bench.pass.in.target_c = 20.5F;
    CHECK(bench.run() == 0.0F);
    CHECK_FALSE(bench.stage.target_changed_recently(bench.pass.in.now_ms));
    bench.pass.in.target_c = kNoValue;
    CHECK(bench.run(20) == 0.0F);
    CHECK_FALSE(known(bench.stage.curve_c()));
    CHECK_FALSE(known(bench.stage.demand_c()));
    bench.pass.in.target_c = 22.5F;  // compared with the last known target, but there is no demand to keep
    CHECK(bench.run() == Approx(2.0));
    CHECK(bench.stage.trim_integral_k() != 0.0F);
}

TEST_CASE("hybrid demand: a change of the target by more than 1 K keeps the demand") {
    DemandBench bench;
    bench.set_room(20.0F);
    bench.run(11);
    const float before = bench.stage.demand_c();
    bench.pass.in.target_c = 18.0F;
    bench.set_room(18.0F);
    CHECK(bench.run() == Approx(-2.0));
    bench.run(10);
    CHECK(bench.stage.demand_c() == near(before).epsilon(0.001));
    CHECK(bench.stage.trim_integral_k() > 1.0F);
}

TEST_CASE("hybrid demand: a change of exactly 1 K does not touch the trim") {
    DemandBench bench;
    bench.run();
    const float before = bench.stage.trim_integral_k();
    bench.pass.in.target_c = 21.0F;
    CHECK(bench.run() == 1.0F);
    CHECK(bench.stage.trim_integral_k() == before);
}

TEST_CASE("hybrid demand: the pause after a new target lasts exactly 30 minutes") {
    DemandBench bench;
    bench.run();
    bench.pass.in.target_c = 21.0F;
    bench.run();
    const std::uint32_t changed = bench.pass.in.now_ms;
    CHECK(bench.stage.target_changed_recently(changed + 1'799'999));
    CHECK_FALSE(bench.stage.target_changed_recently(changed + 1'800'000));
}

TEST_CASE("hybrid demand: fallback without an outside temperature, and back, without a jump") {
    DemandBench bench;
    bench.set_room(20.0F);
    bench.run(11);
    const float with_curve = bench.stage.demand_c();
    bench.pass.in.outside_c = kNoValue;
    bench.run(14'400);
    CHECK(known(bench.stage.curve_c()));
    CHECK(bench.stage.demand_c() == near(with_curve));
    bench.run(11);
    CHECK_FALSE(known(bench.stage.curve_c()));
    CHECK(bench.stage.trim_k() == 0.0F);
    CHECK(bench.stage.demand_c() == near(with_curve));

    bench.set_room(19.9F);
    bench.pass.in.boiler.hot_water_active = true;  // has no effect here: spec 04, H6
    bench.run(100);
    const float with_fallback = bench.stage.demand_c();
    CHECK(with_fallback > with_curve + 3.0F);
    bench.pass.in.outside_c = 5.0F;
    bench.set_room(20.0F);
    bench.run(10);
    CHECK(known(bench.stage.curve_c()));
    CHECK(bench.stage.demand_c() == near(with_fallback));
}

TEST_CASE("hybrid demand: a change of the target during the fallback leaves the trim alone") {
    DemandBench bench;
    bench.pass.in.outside_c = kNoValue;
    bench.run();
    CHECK(bench.stage.demand_c() == Approx(30.0 + 0.02 + 6.0));
    bench.pass.in.target_c = 23.0F;
    CHECK(bench.run() == Approx(3.0));
    CHECK(bench.stage.trim_integral_k() == 0.0F);
    bench.set_room(kNoValue);
    bench.run(10);
    CHECK_FALSE(known(bench.stage.demand_c()));
}

TEST_CASE("hybrid demand: a change of the target after the outside temperature was lost for good") {
    DemandBench bench;
    bench.run();
    bench.pass.in.outside_c = kNoValue;
    bench.run(14'420);
    const float integral = bench.stage.trim_integral_k();
    bench.pass.in.target_c = 22.0F;
    CHECK(bench.run() == Approx(2.0));
    CHECK(bench.stage.trim_integral_k() == integral);  // no curve to compare with
}

TEST_CASE("hybrid demand: new settings bring the integrals within their limits") {
    DemandBench bench;
    bench.stage.set_trim_integral(7.0F, bench.settings);
    bench.settings.trim_limit_k = 3.0F;
    bench.stage.apply(bench.settings);
    CHECK(bench.stage.trim_integral_k() == 3.0F);
}

}  // namespace
