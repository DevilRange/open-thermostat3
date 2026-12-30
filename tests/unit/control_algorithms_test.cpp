#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include "original_behaviour.h"
#include "ot3/heating_band.h"
#include "ot3/pid.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::only;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

TEST_CASE("PID: proportional and integral part") {
    Pid pid;
    pid.set_gains({.kp = 20.0F, .ki = 0.5F});
    CHECK(pid.integral() == 30.0F);
    CHECK(pid.step(21.0F, 20.0F) == 50.5F);  // the integral grows first
    CHECK(pid.integral() == 30.5F);
    CHECK(pid.step(20.0F, 20.5F) == 20.25F);
    CHECK(pid.integral() == 30.25F);
}

TEST_CASE("PID: output and integral stay inside the bounds") {
    Pid pid;
    pid.set_gains({.kp = 20.0F, .ki = 100.0F});
    CHECK(pid.step(25.0F, 20.0F) == 80.0F);
    CHECK(pid.integral() == 80.0F);
    CHECK(pid.step(15.0F, 20.0F) == 10.0F);
    CHECK(pid.integral() == 10.0F);
    pid.set_bounds({.lower_c = 20.0F, .upper_c = 60.0F, .off_at_lower = false});
    CHECK(pid.integral() == 20.0F);
    pid.set_integral(70.0F);
    CHECK(pid.integral() == 60.0F);
    CHECK(pid.bounds().upper_c == 60.0F);
}

TEST_CASE("PID: an unknown temperature gives no heating and leaves the integral alone") {
    Pid pid;
    CHECK(pid.step(kNan, 20.0F) == 10.0F);
    CHECK(pid.step(20.0F, kNan) == 10.0F);
    CHECK(pid.integral() == 30.0F);
}

TEST_CASE("PID: with a floor it goes off at the floor, not above and not below") {
    Pid pid;
    pid.set_gains({.kp = 10.0F, .ki = 0.0F});
    pid.set_bounds({.lower_c = 40.0F, .upper_c = 60.0F, .off_at_lower = true});
    CHECK(pid.integral() == 40.0F);
    CHECK(pid.step(20.0F, 20.0F) == 10.0F);  // exactly the floor
    CHECK(pid.step(20.0F, 20.5F) == 10.0F);
    CHECK(pid.step(20.5F, 20.0F) == 45.0F);
    CHECK(pid.step(kNan, 20.0F) == 10.0F);
}

TEST_CASE("PID: a floor at the cap still heats") {
    Pid pid;
    pid.set_gains({.kp = 10.0F, .ki = 0.0F});
    pid.set_bounds({.lower_c = 50.0F, .upper_c = 50.0F, .off_at_lower = true});
    CHECK(pid.step(20.5F, 20.0F) == 50.0F);
    CHECK(pid.step(20.0F, 20.5F) == 10.0F);
}

TEST_CASE("on/off band: thresholds, and the straight line behind it") {
    const BandSettings band{.top_k = 0.5F, .bottom_k = -0.5F, .curve_offset_c = 50.0F, .curve_slope = -1.0F};
    HeatingBand heating(Deviations{});
    CHECK(std::isnan(heating.flow_setpoint(20.0F, 19.5F, 0.0F, band)));  // at the lower edge: not yet
    CHECK(heating.flow_setpoint(20.0F, 19.25F, 5.0F, band) == 45.0F);
    CHECK(heating.flow_setpoint(20.0F, 20.5F, -5.0F, band) == 55.0F);  // at the upper edge: still
    CHECK(std::isnan(heating.flow_setpoint(20.0F, 20.75F, 5.0F, band)));
    CHECK_FALSE(heating.heating());
}

TEST_CASE("on/off band: an unknown outside temperature keeps the state") {
    HeatingBand heating(Deviations{});
    CHECK(heating.flow_setpoint(20.0F, 10.0F, 0.0F, {}) == 54.0F);
    CHECK(std::isnan(heating.flow_setpoint(20.0F, 30.0F, kNan, {})));
    CHECK(heating.heating());
}

TEST_CASE("on/off band: a room or target that is not a number heats only in the original") {
    for (const bool target_unknown : {true, false}) {
        const float target_c = target_unknown ? kNan : 20.0F;
        const float room_c = target_unknown ? 20.0F : kNan;
        HeatingBand original(as_the_original());
        CHECK(original.flow_setpoint(target_c, room_c, 0.0F, {}) == 54.0F);
        HeatingBand fixed(only(&Deviations::band_off_without_number));
        CHECK(fixed.flow_setpoint(20.0F, 10.0F, 0.0F, {}) == 54.0F);
        CHECK(std::isnan(fixed.flow_setpoint(target_c, room_c, 0.0F, {})));
        CHECK_FALSE(fixed.heating());
    }
}

}  // namespace
