#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include "original_behaviour.h"
#include "ot3/cooling.h"
#include "ot3/flow_limits.h"
#include "ot3/request_rules.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::only;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

TEST_CASE("cap: the lowest of user maximum and boiler limits, up to 100") {
    FlowLimits limits(Deviations{});
    CHECK(limits.cap() == 80);
    limits.set_boiler_limits({.ch_upper_c = 100});
    CHECK(limits.cap() == 80);
    limits.set_boiler_limits({.ch_upper_c = 100, .max_setpoint_c = 95});
    CHECK(limits.cap() == 95);  // no limit of our own (decision 0008)
    limits.set_user_limits(0.0F, 60.9F);
    CHECK(limits.cap() == 60);
    limits.set_boiler_limits({.ch_upper_c = 55, .max_setpoint_c = 95});
    CHECK(limits.cap() == 55);
    limits.set_boiler_limits({.ch_upper_c = 55, .max_setpoint_c = 50});
    CHECK(limits.cap() == 50);
}

TEST_CASE("chMax: 10 means no limit, but the original sends it to the boiler") {
    FlowLimits original(as_the_original());
    original.set_user_limits(0.0F, 10.9F);
    CHECK(original.ch_max() == 10);
    CHECK(original.cap() == 80);
    FlowLimits fixed(only(&Deviations::ch_max_10_is_none));
    fixed.set_user_limits(0.0F, 10.9F);
    CHECK(fixed.ch_max() == 0);
    CHECK(fixed.cap() == 80);
    fixed.set_user_limits(0.0F, kNan);  // the original makes -1 of it
    CHECK(fixed.ch_max() == 0);
    fixed.set_user_limits(0.0F, 11.0F);
    CHECK(fixed.ch_max() == 11);
    CHECK(fixed.cap() == 11);
}

TEST_CASE("K05, chMin: lifts every request; idle is lifted only in the original") {
    FlowLimits original(as_the_original());
    original.set_user_limits(40.0F, 60.0F);
    CHECK(original.apply(20.0F) == 40.0F);
    CHECK(original.apply(10.0F) == 40.0F);
    CHECK(original.apply(kNan) == 10.0F);
    CHECK(original.apply(70.0F) == 60.0F);
    CHECK(original.off_if_idle(10.0F) == 10.0F);
    CHECK(original.pid_bounds().lower_c == 10.0F);
    CHECK_FALSE(original.pid_bounds().off_at_lower);

    FlowLimits fixed(only(&Deviations::idle_is_off));
    fixed.set_user_limits(40.0F, 60.0F);
    CHECK(fixed.apply(20.0F) == 40.0F);
    CHECK(fixed.apply(10.0F) == 40.0F);
    CHECK(fixed.apply(0.0F) == 40.0F);
    CHECK(fixed.apply(kNan) == 10.0F);
    CHECK(std::isnan(fixed.off_if_idle(10.0F)));
    CHECK(fixed.off_if_idle(10.5F) == 10.5F);
    CHECK(fixed.apply(70.0F) == 60.0F);
    CHECK(fixed.pid_bounds().lower_c == 10.0F);
}

TEST_CASE("chMin: none, above the cap, or not a number") {
    FlowLimits limits(Deviations{});
    limits.set_user_limits(9.9F, 0.0F);
    CHECK(limits.ch_min() == 0.0F);
    CHECK(limits.apply(12.0F) == 12.0F);
    limits.set_user_limits(70.0F, 50.0F);
    CHECK(limits.apply(45.0F) == 50.0F);
    limits.set_user_limits(kNan, 50.0F);
    CHECK(limits.ch_min() == 0.0F);
    CHECK(limits.apply(-5.0F) == 10.0F);
}

TEST_CASE("cooling: thresholds and minimum times") {
    Cooling cooling;
    cooling.step(1000, true, 22.25F, 22.0F);
    CHECK_FALSE(cooling.called());
    cooling.step(2000, true, 23.0F, 22.0F);  // at once, there was no call before
    CHECK(cooling.called());
    CHECK(cooling.level_percent() == 50);
    cooling.step(181'999, true, 21.0F, 22.0F);
    CHECK(cooling.called());  // not yet on for 180 s
    CHECK(cooling.level_percent() == 20);
    cooling.step(182'000, true, 21.0F, 22.0F);
    CHECK_FALSE(cooling.called());
    CHECK(cooling.level_percent() == 0);
    cooling.step(481'999, true, 30.0F, 22.0F);
    CHECK_FALSE(cooling.called());  // not yet off for 300 s
    cooling.step(482'000, true, 30.0F, 22.0F);
    CHECK(cooling.called());
    CHECK(cooling.level_percent() == 100);
}

TEST_CASE("cooling: ends at once when it is no longer possible") {
    Cooling cooling;
    cooling.step(1000, false, 30.0F, 22.0F);
    CHECK_FALSE(cooling.called());
    cooling.step(2000, true, 30.0F, 22.0F);
    CHECK(cooling.called());
    cooling.step(3000, false, 30.0F, 22.0F);
    CHECK_FALSE(cooling.called());
    cooling.step(4000, true, kNan, 22.0F);
    CHECK_FALSE(cooling.called());
}

TEST_CASE("cooling: an unknown room keeps the lowest level") {
    Cooling cooling;
    cooling.step(1000, true, 30.0F, 22.0F);
    cooling.step(2000, true, kNan, 22.0F);
    CHECK(cooling.level_percent() == 20);
}

RequestInputs heating_inputs() {
    RequestInputs inputs;
    inputs.flow_c = 45.0F;
    inputs.hot_water_enabled = true;
    return inputs;
}

TEST_CASE("requests: heating") {
    RequestInputs inputs = heating_inputs();
    CHECK(decide_requests(inputs).heating);
    inputs.flow_c = 10.0F;
    CHECK_FALSE(decide_requests(inputs).heating);
    inputs = heating_inputs();
    inputs.mode.ch_enable = false;
    CHECK_FALSE(decide_requests(inputs).heating);
    inputs.hybrid_call = true;
    CHECK(decide_requests(inputs).heating);
}

TEST_CASE("requests: hot water and cooling") {
    RequestInputs inputs = heating_inputs();
    CHECK(decide_requests(inputs).hot_water);
    inputs.hot_water_enabled = false;
    CHECK_FALSE(decide_requests(inputs).hot_water);

    inputs.mode.cooling = inputs.cooling_called = true;
    CHECK(decide_requests(inputs).cooling);
    for (bool* condition : {&inputs.mode.cooling, &inputs.cooling_called}) {
        *condition = false;
        CHECK_FALSE(decide_requests(inputs).cooling);
        *condition = true;
    }
}

TEST_CASE("requests: outside compensation and summer") {
    RequestInputs inputs = heating_inputs();
    CHECK_FALSE(decide_requests(inputs).outside_compensation);
    CHECK_FALSE(decide_requests(inputs).summer);
    inputs.algorithm = Algorithm::Curve;
    CHECK(decide_requests(inputs).outside_compensation);
    inputs.algorithm = Algorithm::Hybrid;
    CHECK_FALSE(decide_requests(inputs).outside_compensation);
    inputs.hybrid_uses_outside = true;
    CHECK(decide_requests(inputs).outside_compensation);
    inputs.hybrid_heating_limited = true;
    CHECK(decide_requests(inputs).summer);
    inputs.mode.manual = true;
    CHECK_FALSE(decide_requests(inputs).outside_compensation);
    CHECK_FALSE(decide_requests(inputs).summer);
    inputs.mode.ch_enable = false;
    CHECK(decide_requests(inputs).summer);
    inputs.hybrid_call = true;
    CHECK_FALSE(decide_requests(inputs).summer);
}

}  // namespace
