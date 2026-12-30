// The lowest water that Hybrid must use in a room that stays too cold for hours. Without a simulated house.
#include <doctest/doctest.h>

#include "flow_bounds.h"
#include "scenario.h"
#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {
namespace {

/// The room stays this much too cold for so many hours, with 5 degrees outside.
double lowest_water(double too_cold_k, int hours) {
    constexpr double kTargetC = 21.0;
    constexpr double kOutsideC = 5.0;
    const Knobs knobs;
    StepInput input;
    Truth truth;
    truth.input = &input;
    truth.knobs = &knobs;
    truth.tick_ms = kMinuteMs;
    truth.settings.algorithm = Algorithm::Hybrid;
    truth.settings.room_setpoint_c = static_cast<float>(kTargetC);
    truth.settings.outside_source = OutsideSource::Boiler;
    truth.room_known = truth.outside_known = true;
    truth.room.has_value = truth.outside.has_value = true;
    truth.room.value_c = truth.air_c = kTargetC - too_cold_k;
    truth.room_lately = Temperatures{.lowest_c = truth.room.value_c, .highest_c = truth.room.value_c};
    truth.outside.value_c = truth.outside_c = kOutsideC;
    truth.outside_lately = Temperatures{.lowest_c = kOutsideC, .highest_c = kOutsideC};
    truth.highest_flow_c = truth.highest_flow_lately_c = 80.0;
    BoundsModel model;
    double lowest_c = 0.0;
    bool may_rest = false;
    for (std::int64_t ms = 0; ms <= hours * kHourMs; ms += truth.tick_ms) {
        // It has been running for a day, so nothing waits any more.
        truth.now_ms = truth.running_ms = kDayMs + ms;
        truth.settings_age_ms = truth.limits_age_ms = truth.link_good_ms = truth.now_ms;
        truth.room.good_ms = truth.outside.good_ms = truth.now_ms;
        input.now_ms = static_cast<std::uint32_t>(truth.now_ms);
        const std::optional<FlowBounds> bounds = model.update(truth);
        lowest_c = bounds ? bounds->lowest_c : 0.0;
        may_rest = may_rest || (bounds && bounds->may_rest);
    }
    CHECK_FALSE(may_rest);
    return lowest_c;
}

TEST_CASE("the longer the room is a little too cold, the warmer the water of Hybrid has to be") {
    const double after_an_hour_c = lowest_water(1.3, 1);
    CHECK(after_an_hour_c > 25);
    CHECK(lowest_water(1.3, 10) > after_an_hour_c + 3);
    // Far away from the target the integral stands still (spec 04, 4.4, step 4).
    CHECK(lowest_water(3, 10) == doctest::Approx(lowest_water(3, 1)));
}

}  // namespace
}  // namespace ot3::sim
