#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>

#include "hybrid_bench.h"
#include "nothing_known.h"
#include "ot3/hybrid_window.h"
#include "ot3/room_filter.h"

// The fixes of HybridDeviations in the governor and the window detection, each against the original.

namespace {

using namespace ot3::hybrid;
using ot3::test::GovernorBench;
using ot3::test::hybrid_with;
using ot3::test::HybridBench;
using ot3::test::kHybridOriginal;
using Fixes = HybridDeviations;

/// 40 s of burning, then hot water for some time: its flame does not count, and it heats the water in the boiler.
GovernorBench interrupted_by_hot_water(const HybridDeviations& deviations, int seconds) {
    GovernorBench bench(deviations);
    bench.pass.ch_burning = true;
    bench.run(40);
    bench.pass.ch_burning = false;
    bench.pass.in.boiler.hot_water_active = true;
    bench.pass.in.boiler.flow_c = 65.0F;
    bench.run(seconds);
    return bench;
}

TEST_CASE("hybrid B70: hot water that interrupts a burn does not cause a pause") {
    GovernorBench original = interrupted_by_hot_water(kHybridOriginal, 200);
    CHECK(original.last.state == State::OffLock);
    CHECK(original.last.degree_minutes == 50.0F);

    GovernorBench fixed =
        interrupted_by_hot_water(hybrid_with({&Fixes::hot_water_is_no_short_burn, &Fixes::burn_hold_needs_flame}), 200);
    CHECK(fixed.last.state == State::Demand);
    CHECK(fixed.last.flow_c == 45.0F);
    CHECK(fixed.last.degree_minutes == 0.0F);
    SUBCASE("degree-minutes count again afterwards") {
        fixed.pass.in.boiler.hot_water_active = false;
        CHECK(fixed.run().degree_minutes > 0.0F);
    }
    SUBCASE("a burner that goes out by itself afterwards still gets its pause") {
        fixed.pass.in.boiler.hot_water_active = false;
        CHECK(fixed.burn(30).state == State::OffLock);
    }
}

TEST_CASE("hybrid B70: the fix without the one of the burn hold lets the setpoint follow the hot water") {
    const GovernorBench bench = interrupted_by_hot_water(hybrid_with({&Fixes::hot_water_is_no_short_burn}), 10);
    CHECK(bench.last.state == State::BurnHold);
    CHECK(bench.last.flow_c == 67.0F);
}

TEST_CASE("hybrid B70: the pause after a short burn has a maximum") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        GovernorBench bench(is_fixed ? hybrid_with({&Fixes::pause_has_a_maximum}) : kHybridOriginal);
        bench.pass.in.boiler.flow_c = 60.0F;  // stays warmer than wanted
        CHECK(bench.burn(40).state == State::OffLock);
        CHECK(bench.run(899).state == State::OffLock);
        CHECK(bench.run().state == (is_fixed ? State::Demand : State::OffLock));
    }
}

TEST_CASE("hybrid B70: a pause that ends in time ends as in the original") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        GovernorBench bench(is_fixed ? hybrid_with({&Fixes::pause_has_a_maximum}) : kHybridOriginal);
        CHECK(bench.burn(40).state == State::OffLock);
        CHECK(bench.run(299).state == State::OffLock);
        CHECK(bench.run().state == State::Demand);
    }
}

TEST_CASE("hybrid B77c: the burn hold ends with the flame") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        GovernorBench bench(is_fixed ? hybrid_with({&Fixes::burn_hold_needs_flame}) : kHybridOriginal);
        bench.pass.in.boiler.flow_c = 60.0F;
        bench.burn(180);  // ends in the step that completes the shortest burn, so it is not a short one
        CHECK(bench.last.state == (is_fixed ? State::Demand : State::BurnHold));
        CHECK(bench.run(60).state == (is_fixed ? State::Demand : State::BurnHold));
        CHECK(bench.last.flow_c < (is_fixed ? 61.0F : 63.0F));
        CHECK((bench.last.flow_c > 61.0F) == !is_fixed);
    }
}

/// The window detection alone, with the heating running.
struct WindowBench {
    explicit WindowBench(const HybridDeviations& deviations) : window(deviations) {
        pass.in.now_ms = 1000;
        pass.in.heating_enabled = true;
        pass.in.boiler.ch_active = true;
        see(20.5F, 0);
    }
    bool see(float room_c, std::uint32_t after_s) {
        pass.in.now_ms = pass.in.now_ms + after_s * 1000;
        pass.in.room_c = room_c;
        pass.new_sensor = sensor_change.step(pass.in.now_ms, pass.in.room_sensor);
        window.step(pass, settings);
        return window.open(pass.in.now_ms);
    }
    /// Three drops that are together `drop_k`.
    bool fall(float drop_k) {
        const float room_c = pass.in.room_c;
        see(room_c - drop_k / 4, 10);
        see(room_c - drop_k / 2, 10);
        return see(room_c - drop_k, 10);
    }
    SensorChange sensor_change;
    WindowDetector window;
    Settings settings;
    Pass pass = ot3::test::kNoPass;
};

TEST_CASE("hybrid B71: an open window needs a drop of 0.5 K") {
    const HybridDeviations fixed = hybrid_with({&Fixes::window_needs_real_drop});
    CHECK(WindowBench(kHybridOriginal).fall(0.25F));
    CHECK_FALSE(WindowBench(fixed).fall(0.25F));
    CHECK_FALSE(WindowBench(fixed).fall(0.4999F));
    CHECK(WindowBench(fixed).fall(0.5F));
}

TEST_CASE("hybrid B71: another sensor is no open window") {
    const HybridDeviations fixed = hybrid_with({&Fixes::window_waits_after_new_sensor});
    WindowBench original(kHybridOriginal);
    original.pass.in.room_sensor = RoomSensorNumber(3);
    CHECK(original.fall(2.0F));

    WindowBench bench(fixed);
    SUBCASE("the sensor at the start is not a new one") {
        CHECK(bench.fall(2.0F));
    }
    SUBCASE("5 minutes without detection, then as before") {
        bench.pass.in.room_sensor = RoomSensorNumber(3);
        CHECK_FALSE(bench.fall(2.0F));
        CHECK_FALSE(bench.see(18.0F, 270));  // 290 s after the change
        CHECK_FALSE(bench.see(17.9F, 9));
        CHECK_FALSE(bench.see(17.8F, 1));  // 300 s: the first value that counts
        CHECK_FALSE(bench.see(17.7F, 10));
        CHECK_FALSE(bench.see(17.6F, 10));
        CHECK(bench.see(17.5F, 10));
    }
    SUBCASE("another change later starts the time again") {
        bench.pass.in.room_sensor = RoomSensorNumber(3);
        bench.see(20.0F, 1);
        bench.see(20.0F, 301);
        bench.pass.in.room_sensor = RoomSensorNumber(0);
        CHECK_FALSE(bench.fall(2.0F));
        bench.see(20.0F, 290);
        CHECK(bench.fall(2.0F));
    }
    SUBCASE("a second change starts the time again") {
        bench.pass.in.room_sensor = RoomSensorNumber(3);
        bench.see(18.0F, 1);
        bench.pass.in.room_sensor = RoomSensorNumber(0);
        bench.see(20.0F, 200);
        bench.see(20.0F, 150);  // 350 s after the first change, 150 s after the second
        CHECK_FALSE(bench.fall(2.0F));
    }
}

TEST_CASE("hybrid B71: another sensor ends the pause of an open window") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        WindowBench bench(is_fixed ? hybrid_with({&Fixes::window_waits_after_new_sensor}) : kHybridOriginal);
        CHECK(bench.fall(2.0F));
        CHECK(bench.see(18.5F, 0));
        bench.pass.in.room_sensor = RoomSensorNumber(3);
        SUBCASE("at once, whatever it says") {
            for (const float room_c : {18.5F, 18.4F, 18.3F}) {
                CHECK(bench.see(room_c, 1) == !is_fixed);
            }
        }
        SUBCASE("at once, even if the new one has no value yet") {
            CHECK(bench.see(kNoValue, 1) == !is_fixed);
            CHECK(bench.see(18.5F, 1) == !is_fixed);
        }
        SUBCASE("a window that is still open is found again") {
            bench.see(18.5F, 1);
            bench.see(18.5F, 300);
            CHECK(bench.fall(2.0F));
        }
    }
}

TEST_CASE("hybrid B71: with another sensor heat is requested in the next pass") {
    for (const bool is_fixed : {false, true}) {
        for (const float difference_k : {1.5F, 0.0F, -1.5F}) {
            CAPTURE(is_fixed);
            CAPTURE(difference_k);
            HybridBench bench({}, is_fixed ? HybridDeviations{} : kHybridOriginal);
            bench.inputs.boiler.ch_active = true;
            bench.inputs.target_c = 22.0F;
            bench.inputs.room_c = 21.0F;
            bench.run(3600);
            for (int i = 0; i < 4; ++i) {
                bench.inputs.room_c -= 0.3F;
                bench.run(10);
            }
            CHECK(bench.algorithm.result().window_open);
            CHECK_FALSE(bench.algorithm.result().decision.heat);
            bench.inputs.room_sensor = RoomSensorNumber(3);
            bench.inputs.room_c += difference_k;
            CHECK(bench.run().decision.heat == (is_fixed || difference_k > 0.0F));
        }
    }
}

/// The room sensor makes one step, seen through the room filter.
bool step_is_a_window(const HybridDeviations& deviations, float step_k) {
    HybridBench bench({}, deviations);
    ot3::control::RoomFilter filter{ot3::Deviations{}};
    bench.inputs.boiler.ch_active = true;
    bool found = false;
    for (int second = 0; second < 1200; ++second) {
        filter.step(second < 300 ? 20.0F : 20.0F + step_k);
        bench.inputs.room_c = filter.value();
        found = bench.run().window_open || found;
    }
    return found;
}

TEST_CASE("hybrid B71: one step of the sensor of 0.5 K is no window, one of 0.6 K is") {
    CHECK(step_is_a_window(kHybridOriginal, -0.2F));
    CHECK_FALSE(step_is_a_window(HybridDeviations{}, -0.5F));
    CHECK(step_is_a_window(HybridDeviations{}, -0.6F));
}

TEST_CASE("hybrid F06: the window detection can be switched off") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        HybridBench bench({}, is_fixed ? HybridDeviations{} : kHybridOriginal);
        bench.inputs.boiler.ch_active = true;
        const auto fall = [&bench](float step_k) {
            for (int i = 0; i < 4; ++i) {
                bench.inputs.room_c -= step_k;
                bench.run(10);
            }
            return bench.algorithm.result().window_open;
        };
        bench.run(10);
        SUBCASE("on") {
            CHECK(fall(0.5F));
            CHECK_FALSE(bench.algorithm.result().decision.heat);
            SUBCASE("switched off during the pause, and on again") {
                bench.settings.detect_open_window = false;
                bench.algorithm.apply(bench.settings);
                CHECK_FALSE(bench.run().window_open);
                CHECK(bench.algorithm.result().decision.heat);
                bench.settings.detect_open_window = true;
                bench.algorithm.apply(bench.settings);
                CHECK_FALSE(bench.run(60).window_open);
                CHECK(fall(0.5F));
            }
        }
        SUBCASE("off") {
            bench.settings.detect_open_window = false;
            bench.algorithm.apply(bench.settings);
            for (int i = 0; i < 60; ++i) {
                bench.inputs.room_c -= i % 10 == 0 ? 0.5F : 0.0F;
                CHECK_FALSE(bench.run().window_open);
                CHECK(bench.algorithm.result().decision.heat);
            }
        }
        SUBCASE("drops from before do not count") {
            const auto fall_once = [&bench] {
                bench.inputs.room_c -= 0.5F;
                return bench.run(10).window_open;
            };
            CHECK_FALSE(fall_once());
            CHECK_FALSE(fall_once());
            bench.settings.detect_open_window = false;
            bench.algorithm.apply(bench.settings);
            bench.run();
            bench.settings.detect_open_window = true;
            bench.algorithm.apply(bench.settings);
            CHECK_FALSE(fall_once());
            CHECK_FALSE(fall_once());
            CHECK_FALSE(fall_once());
            CHECK(fall_once());
        }
    }
}

constexpr std::uint32_t kHalfRangeMs = 0x8000'0000U;  // 24.9 days
constexpr std::uint32_t kPauseMs = 1'000'000;         // some time in which a defrost ends
constexpr std::uint32_t kWindowPauseMs = 1'860'000;   // the same for an open window

/// The heating is off for this time.
void stay_off(HybridBench& bench, std::uint32_t duration_ms) {
    constexpr std::uint32_t kStepMs = 60'000;
    bench.inputs.heating_enabled = false;
    for (std::uint32_t passed = 0; passed < duration_ms; passed += kStepMs) {
        bench.inputs.now_ms = bench.inputs.now_ms + kStepMs;
        bench.algorithm.step(bench.inputs);
    }
    bench.inputs.heating_enabled = true;
}

/// Another algorithm heats for this time.
void pass_by(HybridBench& bench, std::uint32_t duration_ms) {
    constexpr std::uint32_t kStepMs = 60'000;
    for (std::uint32_t passed = 0; passed < duration_ms; passed += kStepMs) {
        bench.inputs.now_ms = bench.inputs.now_ms + kStepMs;
        bench.algorithm.skip(bench.inputs.now_ms);
    }
}

TEST_CASE("hybrid B76: a defrost does not come back after weeks") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        Settings settings;
        settings.appliance = Appliance::HeatPump;
        HybridBench bench(settings, is_fixed ? hybrid_with({&Fixes::end_times_are_cleared}) : kHybridOriginal);
        bench.inputs.boiler.ch_active = true;
        bench.inputs.boiler.flame = true;
        bench.run(200);
        bench.inputs.boiler.flow_c -= 6.0F;
        bench.run(2);
        CHECK(bench.algorithm.result().decision.state == State::Defrost);
        SUBCASE("it ends while Hybrid heats, then another algorithm heats") {
            CHECK(bench.run(880).decision.state == State::Defrost);
            CHECK(bench.run(60).decision.state != State::Defrost);
            pass_by(bench, kHalfRangeMs);
        }
        SUBCASE("it ends while another algorithm heats") {
            pass_by(bench, kHalfRangeMs + kPauseMs);
        }
        SUBCASE("it ends while the heating is off") {
            stay_off(bench, kHalfRangeMs + kPauseMs);
        }
        CHECK((bench.run(3).decision.state == State::Defrost) == !is_fixed);
    }
}

TEST_CASE("hybrid B76: nor does an open window") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        HybridBench bench({}, is_fixed ? hybrid_with({&Fixes::end_times_are_cleared}) : kHybridOriginal);
        bench.inputs.boiler.ch_active = true;
        for (int i = 0; i < 5; ++i) {
            bench.run(10);
            bench.inputs.room_c -= 0.2F;
        }
        CHECK(bench.algorithm.result().window_open);
        SUBCASE("it ends while Hybrid heats, then another algorithm heats") {
            CHECK_FALSE(bench.run(static_cast<int>(kWindowPauseMs / 1000)).window_open);
            pass_by(bench, kHalfRangeMs);
        }
        SUBCASE("it ends while another algorithm heats") {
            pass_by(bench, kHalfRangeMs + kWindowPauseMs);
        }
        SUBCASE("it ends while the heating is off") {
            stay_off(bench, kHalfRangeMs + kWindowPauseMs);
        }
        CHECK(bench.run().window_open == !is_fixed);
    }
}

}  // namespace
