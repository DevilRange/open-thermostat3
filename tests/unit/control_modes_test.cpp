#include <doctest/doctest.h>

#include "original_behaviour.h"
#include "ot3/mode_table.h"
#include "ot3/room_temperature.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::only;

HeatingSettings in_mode(HeatingMode mode, bool heat_on_failure = false) {
    HeatingSettings settings;
    settings.mode = mode;
    settings.heat_on_sensor_failure = heat_on_failure;
    settings.manual_setpoint_c = 55.0F;
    settings.sensor_failure_setpoint_c = 38.0F;
    return settings;
}

constexpr bool kHealthy = false;
constexpr bool kFailed = true;

TEST_CASE("mode table: a healthy sensor") {
    const ModeDecision before{.ch_enable = false, .manual = true, .manual_setpoint_c = 33.0F, .cooling = false};
    const ModeDecision heat = decide_mode(before, in_mode(HeatingMode::Heat), kHealthy, {});
    CHECK(heat.ch_enable);
    CHECK_FALSE(heat.manual);
    CHECK(heat.manual_setpoint_c == 33.0F);  // stays
    CHECK_FALSE(decide_mode(before, in_mode(HeatingMode::Off), kHealthy, {}).ch_enable);
    const ModeDecision cool = decide_mode(before, in_mode(HeatingMode::Cool), kHealthy, {});
    CHECK(cool.cooling);
    CHECK_FALSE(cool.ch_enable);
}

TEST_CASE("mode table: manual mode does not look at the sensor") {
    for (const bool failure : {kHealthy, kFailed}) {
        const ModeDecision manual = decide_mode({}, in_mode(HeatingMode::Manual), failure, {});
        CHECK(manual.ch_enable);
        CHECK(manual.manual);
        CHECK(manual.manual_setpoint_c == 55.0F);
    }
}

TEST_CASE("mode table: heating without a sensor only if wanted") {
    const ModeDecision wanted = decide_mode({}, in_mode(HeatingMode::Heat, true), kFailed, {});
    CHECK(wanted.ch_enable);
    CHECK(wanted.manual);
    CHECK(wanted.manual_setpoint_c == 38.0F);
    CHECK_FALSE(decide_mode({}, in_mode(HeatingMode::Heat, false), kFailed, {}).ch_enable);
    CHECK_FALSE(decide_mode({}, in_mode(HeatingMode::Cool, true), kFailed, {}).ch_enable);
    CHECK_FALSE(decide_mode({}, in_mode(HeatingMode::Cool, true), kFailed, {}).cooling);
}

TEST_CASE("B02: mode off does not heat because of a failed sensor") {
    const HeatingSettings off = in_mode(HeatingMode::Off, true);
    CHECK(decide_mode({}, off, kFailed, as_the_original()).ch_enable);
    const ModeDecision fixed = decide_mode({}, off, kFailed, only(&Deviations::off_ignores_sensor_failure));
    CHECK_FALSE(fixed.ch_enable);
    CHECK(fixed.manual);  // so that Hybrid does not decide on an old room value
}

TEST_CASE("B02: a mode that does not exist is off, also with a failed sensor") {
    const HeatingSettings unknown = in_mode(static_cast<HeatingMode>(7), true);
    CHECK_FALSE(decide_mode({}, unknown, kHealthy, {}).ch_enable);
    CHECK_FALSE(decide_mode({}, unknown, kFailed, {}).ch_enable);
    CHECK_FALSE(decide_mode({}, unknown, kFailed, {}).cooling);
    CHECK(decide_mode({}, unknown, kFailed, as_the_original()).ch_enable);
}

TEST_CASE("room state: not ready changes nothing, bad is a failure, good ends it") {
    RoomState state = next_room_state({}, {.ready = false, .good = false, .value_c = 9.0F});
    CHECK_FALSE(state.valid);
    CHECK_FALSE(state.failed);
    state = next_room_state(state, {.ready = true, .good = true, .value_c = 20.0F});
    CHECK(state.valid);
    CHECK(state.ready);
    CHECK(state.raw_c == 20.0F);
    state = next_room_state(state, {.ready = true, .good = false, .value_c = 9.0F});
    CHECK(state.failed);
    CHECK(state.valid);
    CHECK(state.raw_c == 20.0F);
    state = next_room_state(state, {.ready = false, .good = false, .value_c = 9.0F});
    CHECK(state.failed);
    CHECK_FALSE(state.ready);
    state = next_room_state(state, {.ready = true, .good = true, .value_c = 21.0F});
    CHECK_FALSE(state.failed);
}

}  // namespace
