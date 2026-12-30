#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include "control_rig.h"
#include "original_behaviour.h"
#include "ot3/room_filter.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::ControlRig;
using ot3::test::only;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kInfinity = std::numeric_limits<float>::infinity();
constexpr float kBadFactors[] = {0.0F, -0.5F, 1.5F, 2.0F, 2.5F, kNan, kInfinity, -kInfinity};

Deviations all_but_factor_check() {
    Deviations deviations;
    deviations.filter_factor_checked = false;
    return deviations;
}

TEST_CASE("room filter: starts with the first value") {
    RoomFilter filter(Deviations{});
    filter.set_factor(0.25F);
    CHECK_FALSE(filter.known());
    filter.step(20.0F);
    CHECK(filter.known());
    CHECK(filter.value() == 20.0F);
    filter.step(24.0F);
    CHECK(filter.value() == 21.0F);
}

TEST_CASE("the room filter recovers from a value that is not finite") {
    for (const float broken_c : {kNan, kInfinity, -kInfinity}) {
        RoomFilter original(as_the_original());
        original.step(broken_c);
        original.step(20.0F);
        CHECK_FALSE(std::isfinite(original.value()));
        RoomFilter fixed(only(&Deviations::filter_recovers));
        fixed.step(broken_c);
        fixed.step(20.0F);
        CHECK(fixed.value() == 20.0F);
    }
}

/// The filtered value one step after a jump from 20 to 30 degrees.
float after_a_step(const Deviations& deviations, float factor) {
    RoomFilter filter(deviations);
    filter.set_factor(factor);
    filter.step(20.0F);
    filter.step(30.0F);
    return filter.value();
}

TEST_CASE("B85: only a factor above 0 and up to 1 is used, otherwise the default") {
    const Deviations fixed = only(&Deviations::filter_factor_checked);
    const float with_default_c = after_a_step(fixed, 0.00833F);
    CHECK(with_default_c == doctest::Approx(20.0833));
    for (const float factor : kBadFactors) {
        CAPTURE(factor);
        CHECK(after_a_step(fixed, factor) == with_default_c);
    }
    CHECK(after_a_step(fixed, 1.0F) == 30.0F);
    CHECK(after_a_step(fixed, std::nextafter(1.0F, 2.0F)) == with_default_c);
    CHECK(after_a_step(fixed, std::numeric_limits<float>::denorm_min()) == 20.0F);
    CHECK(after_a_step(as_the_original(), 0.0F) == 20.0F);
    CHECK(after_a_step(as_the_original(), 2.0F) == 40.0F);
    CHECK(std::isnan(after_a_step(as_the_original(), kNan)));
}

TEST_CASE("B85: a bad factor after a good one also gives the default, not the good one") {
    for (const float factor : kBadFactors) {
        CAPTURE(factor);
        RoomFilter filter(only(&Deviations::filter_factor_checked));
        filter.set_factor(0.5F);
        filter.step(20.0F);
        filter.set_factor(factor);
        filter.step(30.0F);
        CHECK(filter.value() == doctest::Approx(20.0833));
    }
}

/// A room at 20 degrees that is at 26 after 20 s; wanted 21, outside 5.
struct WarmRoom : ControlRig {
    WarmRoom(Algorithm algorithm, float factor, const Deviations& deviations) : ControlRig(deviations) {
        settings.heating.mode = HeatingMode::Heat;
        settings.heating.algorithm = algorithm;
        settings.heating.room_filter_factor = factor;
        settings.sensors.room_source = RoomSource::Pushed;
        settings.sensors.outside_source = OutsideSource::Boiler;
        readings.boiler = {.value_c = 5.0F, .valid = true, .usable = true, .has_sensor = true};
        hybrid.flow_c = 40.0F;
        pass();
    }
    void step() {
        constexpr int kColdPasses = 20;
        passes_with_room(1, steps_ < kColdPasses ? 20.0F : 26.0F);
        ++steps_;
    }

private:
    int steps_ = 0;
};

constexpr int kPasses = 1800;

/// Passes in which a room with this factor is treated in another way than with the default one.
int different_passes(Algorithm algorithm, float factor) {
    WarmRoom expected(algorithm, defaults::kRoomFilterFactor, {});
    WarmRoom actual(algorithm, factor, {});
    int differences = 0;
    for (int pass = 0; pass < kPasses; ++pass) {
        expected.step();
        actual.step();
        const bool same = actual.controller.flow_setpoint() == expected.controller.flow_setpoint() &&
                          actual.controller.room().value() == expected.controller.room().value() &&
                          actual.requests().heating == expected.requests().heating;
        differences += same ? 0 : 1;
    }
    // With Hybrid only a stand-in decides here.
    CHECK(actual.requests().heating == (algorithm == Algorithm::Hybrid));
    return differences;
}

TEST_CASE("B85: with a bad factor every algorithm works as with the default one") {
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Curve, Algorithm::ConstantFlow, Algorithm::Hybrid}) {
        for (const float factor : kBadFactors) {
            CAPTURE(static_cast<int>(algorithm));
            CAPTURE(factor);
            CHECK(different_passes(algorithm, factor) == 0);
        }
    }
}

TEST_CASE("B85: without the check a factor of 0 heats a room that is too warm, as in the original") {
    for (const Deviations& deviations : {as_the_original(), all_but_factor_check()}) {
        for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Curve, Algorithm::ConstantFlow}) {
            CAPTURE(static_cast<int>(algorithm));
            WarmRoom rig(algorithm, 0.0F, deviations);
            for (int pass = 0; pass < kPasses; ++pass) {
                rig.step();
            }
            CHECK(rig.requests().heating);
            CHECK(rig.controller.room().value() == 20.0F);
            if (algorithm == Algorithm::Curve) {
                CHECK(rig.controller.flow_setpoint() == 48.0F);
            }
        }
    }
}

TEST_CASE("without the check a NaN as factor does not switch the heating on and off") {
    for (const Deviations& deviations :
         {only(&Deviations::filter_recovers), all_but_factor_check(), as_the_original()}) {
        WarmRoom rig(Algorithm::Pid, kNan, deviations);
        rig.step();  // the first value needs no factor
        for (int pass = 0; pass < 6; ++pass) {
            rig.step();
            CHECK(std::isnan(rig.controller.room().value()));
            CHECK(rig.controller.flow_setpoint() == 10.0F);
            CHECK_FALSE(rig.requests().heating);
        }
        rig.settings.heating.room_filter_factor = 0.5F;
        rig.change_settings();
        rig.step();
        CHECK(std::isfinite(rig.controller.room().value()) == deviations.filter_recovers);
    }
}

}  // namespace
