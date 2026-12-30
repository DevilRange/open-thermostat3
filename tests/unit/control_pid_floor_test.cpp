// F10: the PID floor.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>

#include "heating_rig.h"
#include "ot3/fallback_limits.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::HeatingRig;

constexpr float kOff = 10.0F;

/// A cold or warm room and a PID that only looks at the present error, so its integral stays.
struct FloorRig : HeatingRig {
    explicit FloorRig(float floor_c, float ch_min_c = 0.0F, float ch_max_c = 0.0F)
        : HeatingRig(HeatingMode::Heat, Algorithm::Pid) {
        settings.heating.pid = {.kp = 20.0F, .ki = 0.0F};
        settings.heating.room_filter_factor = 1.0F;
        settings.heating.ch_min_c = ch_min_c;
        settings.heating.ch_max_c = ch_max_c;
        set_floor(floor_c);
    }
    void set_floor(float floor_c) {
        settings.heating.pid_floor_c = floor_c;
        change_settings();
    }
    /// The flow setpoint with the room this much too cold; the target is 21.
    float flow_at(float error_k) {
        passes_with_room(1, 21.0F - error_k);
        CHECK(requests().heating == (controller.flow_setpoint() > kOff));
        return controller.flow_setpoint();
    }
    [[nodiscard]] float integral() const { return controller.pid().integral(); }
};

TEST_CASE("F10: result and integral never go below the floor, and at it heating is off") {
    FloorRig rig(37.0F);
    CHECK(rig.flow_at(0.5F) == 47.0F);  // integral 30, lifted to 37
    CHECK(rig.integral() == 37.0F);
    CHECK(rig.flow_at(0.0625F) == 38.25F);
    CHECK(rig.flow_at(0.0F) == kOff);  // exactly the floor
    CHECK(rig.flow_at(-2.0F) == kOff);
    CHECK(rig.integral() == 37.0F);
    rig.settings.heating.pid.ki = 1.0F;
    rig.change_settings();
    CHECK(rig.flow_at(-2.0F) == kOff);
    CHECK(rig.integral() == 37.0F);
    CHECK(rig.flow_at(1.0F) == 58.0F);
    CHECK(rig.integral() == 38.0F);
}

TEST_CASE("F10: a change acts in the same pass") {
    FloorRig rig(0.0F);
    CHECK(rig.flow_at(0.5F) == 40.0F);
    rig.set_floor(45.0F);
    CHECK(rig.flow_at(0.5F) == 55.0F);
    CHECK(rig.integral() == 45.0F);
    rig.set_floor(37.0F);
    CHECK(rig.flow_at(0.0F) == 45.0F);  // the integral stays
    rig.set_floor(0.0F);
    CHECK(rig.flow_at(-1.0F) == 25.0F);
    CHECK(rig.flow_at(-2.0F) == kOff);
}

TEST_CASE("F10: a floor below 10, or one that is not a number, is none") {
    for (const float none_c :
         {0.0F, -5.0F, 9.9F, 10.0F, std::numeric_limits<float>::quiet_NaN(), -std::numeric_limits<float>::infinity()}) {
        CAPTURE(none_c);
        FloorRig rig(none_c);
        CHECK(rig.flow_at(-0.5F) == 20.0F);
        CHECK(rig.integral() == 30.0F);
        CHECK(rig.controller.pid().bounds().lower_c == 10.0F);
    }
}

TEST_CASE("F10: near or above the highest flow setpoint the PID keeps 5 K, and a cold room is heated") {
    struct Case {
        float floor_c;
        float ch_max_c;
        float lower_c;
    };
    for (const Case& now : {Case{51.0F, 56.0F, 51.0F}, Case{51.5F, 56.0F, 51.0F}, Case{56.0F, 56.0F, 51.0F},
                            Case{60.0F, 56.0F, 51.0F}, Case{60.0F, 20.0F, 15.0F}, Case{60.0F, 14.0F, 10.0F}}) {
        CAPTURE(now.floor_c);
        CAPTURE(now.ch_max_c);
        for (const float kp : {20.0F, 0.0F}) {
            CAPTURE(kp);
            FloorRig rig(now.floor_c, 0.0F, now.ch_max_c);
            rig.settings.heating.pid = {.kp = kp, .ki = 0.01F};
            (void)rig.flow_at(0.0F);
            CHECK(rig.controller.pid().bounds().lower_c == now.lower_c);
            rig.passes_with_room(600, 18.0F);
            CHECK(rig.controller.flow_setpoint() == now.ch_max_c);
            CHECK(rig.requests().heating);
            rig.passes_with_room(2000, 24.0F);
            CHECK(rig.controller.flow_setpoint() == kOff);
            CHECK_FALSE(rig.requests().heating);
        }
    }
}

TEST_CASE("F10: a limit of the boiler below the floor") {
    FloorRig rig(45.0F);
    CHECK(rig.flow_at(0.5F) == 55.0F);
    rig.controller.set_boiler_limits({.ch_upper_c = 80, .max_setpoint_c = 40});
    CHECK(rig.flow_at(0.125F) == 40.0F);
    CHECK(rig.integral() == 40.0F);
    CHECK(rig.controller.pid().bounds().lower_c == 35.0F);
    CHECK(rig.flow_at(-0.125F) == 37.5F);
    CHECK(rig.flow_at(-0.25F) == kOff);
    rig.controller.set_boiler_limits({.ch_upper_c = 80, .max_setpoint_c = 80});
    CHECK(rig.flow_at(0.125F) == 47.5F);
}

TEST_CASE("F10: chMin lifts what the PID asks for above its floor, and nothing else") {
    FloorRig above(37.0F, 45.0F);
    CHECK(above.flow_at(0.0625F) == 45.0F);
    CHECK(above.flow_at(0.0F) == kOff);
    CHECK(above.flow_at(0.5F) == 47.0F);
    FloorRig below(45.0F, 40.0F);
    CHECK(below.flow_at(0.0625F) == 46.25F);
    CHECK(below.flow_at(0.0F) == kOff);
    FloorRig none(0.0F, 40.0F);
    CHECK(none.flow_at(0.0F) == 40.0F);
    CHECK(none.flow_at(-0.5F) == 40.0F);
    CHECK(none.flow_at(-1.0F) == kOff);
}

TEST_CASE("F10: a stored integral below the floor is lifted to it") {
    FloorRig rig(37.0F);
    CHECK(rig.flow_at(0.0F) == kOff);
    rig.controller.restore_integral(20.0F);
    CHECK(rig.integral() == 37.0F);
    rig.controller.restore_integral(44.0F);
    CHECK(rig.integral() == 44.0F);
}

TEST_CASE("F10: nobody but the PID looks at the floor") {
    struct Case {
        HeatingMode mode;
        Algorithm algorithm;
        float error_k;
    };
    for (const float ch_min_c : {0.0F, 40.0F}) {
        for (const Case& now :
             {Case{HeatingMode::Heat, Algorithm::Curve, 2.0F}, Case{HeatingMode::Heat, Algorithm::Curve, -2.0F},
              Case{HeatingMode::Heat, Algorithm::ConstantFlow, 2.0F}, Case{HeatingMode::Heat, Algorithm::Hybrid, 2.0F},
              Case{HeatingMode::Manual, Algorithm::Pid, 2.0F}, Case{HeatingMode::Off, Algorithm::Hybrid, 2.0F},
              Case{HeatingMode::Off, Algorithm::Pid, 2.0F}}) {
            CAPTURE(static_cast<int>(now.mode));
            CAPTURE(static_cast<int>(now.algorithm));
            std::array<float, 2> flows_c{};
            for (float& flow_c : flows_c) {
                FloorRig rig(&flow_c == flows_c.data() ? 0.0F : 55.0F, ch_min_c);
                rig.settings.heating.mode = now.mode;
                rig.settings.heating.algorithm = now.algorithm;
                rig.settings.heating.manual_setpoint_c = 30.0F;
                rig.settings.heating.band.curve_offset_c = 35.0F;
                rig.hybrid.flow_c = 33.0F;
                flow_c = rig.flow_at(now.error_k);
            }
            CHECK(flows_c[0] == flows_c[1]);
        }
    }
    FloorRig failed(55.0F);
    failed.settings.heating.heat_on_sensor_failure = true;
    failed.settings.heating.sensor_failure_setpoint_c = 35.0F;
    (void)failed.flow_at(1.0F);
    failed.pass(fallback::kPushedLimitMs + 1000);
    CHECK(failed.controller.flow_setpoint() == 35.0F);
}

TEST_CASE("F10: another algorithm for a while leaves the integral above the floor") {
    FloorRig rig(37.0F);
    (void)rig.flow_at(0.5F);
    rig.controller.restore_integral(44.0F);
    for (const Algorithm algorithm : {Algorithm::Hybrid, Algorithm::Curve, Algorithm::Pid}) {
        rig.settings.heating.algorithm = algorithm;
        rig.change_settings();
        (void)rig.flow_at(-0.125F);
        CHECK(rig.integral() == 44.0F);
    }
    CHECK(rig.controller.flow_setpoint() == 41.5F);
}

/// The PID of the owner's patched original, whose chMin is the floor: lower bound of the integral, and a result at or
/// below it is no heating.
struct PatchedPid {
    float step(float error_k) {
        integral_c = limited(std::fma(gains.ki, error_k, integral_c));
        const float wanted_c = std::fma(gains.kp, error_k, integral_c);
        return wanted_c > ch_min_c ? std::min(wanted_c, cap_c) : kOff;
    }
    [[nodiscard]] float limited(float value_c) const { return std::clamp(value_c, ch_min_c, cap_c); }

    PidGains gains;
    float ch_min_c = 37.0F;
    float cap_c = 56.0F;
    float integral_c = 30.0F;
};

TEST_CASE("F10: with a floor and without chMin the same as the owner's patch with that chMin") {
    std::mt19937 random(10);
    const auto one_of = [&random](auto... values) {
        const std::array<float, sizeof...(values)> all{values...};
        return all.at(random() % all.size());
    };
    int heating_passes = 0;
    int passes = 0;
    for (int run = 0; run < 40; ++run) {
        FloorRig rig(37.0F);
        PatchedPid patched;
        float room_c = 20.0F;
        for (int pass = 0; pass < 2000; ++pass) {
            if (pass % 250 == 0) {
                patched.gains = {.kp = one_of(0.0F, 15.0F, 20.0F, 30.0F), .ki = one_of(0.0F, 0.008F, 0.1F)};
                patched.ch_min_c = one_of(10.0F, 35.0F, 37.0F, 40.5F, 45.0F);
                patched.cap_c = one_of(50.0F, 56.0F, 70.0F);
                patched.integral_c = patched.limited(patched.integral_c);
                rig.settings.heating.pid = patched.gains;
                rig.settings.heating.ch_max_c = patched.cap_c;
                rig.set_floor(patched.ch_min_c);
            }
            room_c = std::clamp(room_c + one_of(-0.0625F, 0.0F, 0.0F, 0.0625F), 19.0F, 23.0F);
            const float expected_c = patched.step(21.0F - room_c);
            rig.passes_with_room(1, room_c);
            REQUIRE(rig.controller.flow_setpoint() == expected_c);
            REQUIRE(rig.integral() == patched.integral_c);
            heating_passes += expected_c > kOff ? 1 : 0;
            ++passes;
        }
    }
    CHECK(heating_passes > passes / 10);
    CHECK(heating_passes < passes * 9 / 10);
}

}  // namespace
