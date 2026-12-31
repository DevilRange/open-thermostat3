// F01, no. 5: what a sensor says that is wrong but possible must not spoil the learned difference, because the room is
// heated by it as long as the built-in sensor stands in (docs/features/F01-sensor-fallback.md).
#include <doctest/doctest.h>

#include <cmath>

#include "fallback_rig.h"

namespace {

using namespace ot3::control;
using ot3::test::FallbackRig;
using ot3::test::is_near;

constexpr float kRoomC = 21.0F;     // what the good thermometer says; the built-in sensor shows 2 K more
constexpr int kLimitMinutes = 16;   // a pushed value is used for so long
constexpr int kLearnMinutes = 480;  // 8 h

/// The room temperature comes from outside, once a minute.
struct PushedRig : FallbackRig {
    PushedRig() { settings.sensors.room_source = RoomSource::Pushed; }
    void minutes_with(int count, float value_c) {
        for (int i = 0; i < count; ++i) {
            push_room(value_c);
            minutes(1);
        }
    }
    /// By how much the room temperature in use is wrong. The room is colder than its target by so much.
    [[nodiscard]] double error_k() const { return static_cast<double>(used_c() - kRoomC); }
};

/// 4 minutes of this value, then 1 minute without one, again and again: never back for 5 minutes.
void come_and_go(FallbackRig& rig, int total_minutes, float value_c) {
    constexpr int kGoodMinutes = 4;
    for (int minute = 0; minute < total_minutes; minute += kGoodMinutes + 1) {
        rig.chosen_is_good(value_c);
        rig.minutes(kGoodMinutes);
        rig.chosen_fails();
        rig.minutes(1);
    }
}

TEST_CASE("fallback: an hour of 60 degrees from outside spoils the difference by no more than its share of the time") {
    PushedRig rig;
    rig.minutes_with(kLearnMinutes, kRoomC);
    rig.minutes_with(60, 60.0F);
    rig.minutes(kLimitMinutes + 1);
    REQUIRE(rig.active());
    // 76 of 556 minutes with +3 K, the limit of a difference, instead of -2 K: 0.68 K
    CHECK(rig.error_k() == doctest::Approx(0.68).epsilon(0.05));
}

TEST_CASE("fallback: 10 minutes of 0 degrees do not make the room too warm") {
    PushedRig rig;
    rig.minutes_with(kLearnMinutes, kRoomC);
    rig.minutes_with(10, 0.0F);
    rig.minutes(kLimitMinutes + 1);
    REQUIRE(rig.active());
    CHECK(std::fabs(rig.error_k()) < 0.1);  // 26 of 506 minutes with -3 K
}

TEST_CASE("fallback: a known difference learns nothing from a sensor that is not back yet") {
    FallbackRig rig;
    rig.minutes(kLearnMinutes);
    rig.chosen_fails();
    rig.minutes(1);
    come_and_go(rig, 10 * 60, 60.0F);
    REQUIRE(rig.active());
    CHECK(is_near(rig.used_c(), 21.0));
}

TEST_CASE("fallback: nor does it while it is switched off, or while the built-in sensor has failed too") {
    for (const bool enabled : {false, true}) {
        CAPTURE(enabled);
        FallbackRig rig(enabled);
        rig.learn();
        for (int round = 0; round < 60; ++round) {  // 4 of 5 minutes with 60 degrees
            rig.chosen_fails();
            rig.builtin.connected = false;
            rig.minutes(3);  // longer than the limit of the built-in sensor
            rig.builtin.connected = true;
            rig.chosen_is_good(60.0F);
            rig.minutes(4);
        }
        rig.chosen_fails();
        rig.change([](ot3::control::ControlSettings& settings) { settings.sensors.fallback_to_builtin = true; });
        rig.minutes(1);
        CHECK(rig.active());
        CHECK(is_near(rig.used_c(), 21.0));
    }
}

TEST_CASE("fallback: as long as nothing is known, it learns also from a sensor that comes and goes") {
    FallbackRig rig;
    rig.chosen_fails();
    rig.minutes(1);
    come_and_go(rig, 7 * 60, kRoomC);
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 23.0));  // 5.6 h with both
    come_and_go(rig, 60, kRoomC);
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 21.0));
}

TEST_CASE("fallback: a difference that becomes known during it counts as another sensor, once and at the jump") {
    FallbackRig rig;
    rig.chosen_fails();
    rig.minutes(1);
    const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;
    come_and_go(rig, 7 * 60, kRoomC);
    CHECK_FALSE(rig.sensors.orders().room_fallback.is_corrected);
    CHECK(rig.sensors.orders().room_sensor_changes == changes);
    rig.chosen_is_good(kRoomC);
    int passes = 0;
    for (; is_near(rig.used_c(), 23.0) && passes < 4 * 60 * 60; ++passes) {
        CHECK(rig.sensors.orders().room_sensor_changes == changes);
        passes % 300 < 240 ? rig.chosen_is_good(kRoomC) : rig.chosen_fails();
        rig.pass();
    }
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 21.0));  // the jump
    CHECK(rig.sensors.orders().room_fallback.is_corrected);
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);
    rig.chosen_fails();
    rig.minutes(1);
    come_and_go(rig, 10 * 60, kRoomC - 2.0F);
    CHECK(rig.active());
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);
}

TEST_CASE("fallback: a known difference that goes on changing, or that is there from the start, counts no further") {
    FallbackRig rig;
    rig.learn();
    const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;
    rig.chosen_is_good(22.0F);
    rig.minutes(12 * 60);  // from -2 K towards -1 K
    CHECK(rig.sensors.orders().room_sensor_changes == changes);
    CHECK_FALSE(rig.sensors.orders().room_fallback.is_corrected);  // no fallback, so nothing is
    rig.chosen_fails();
    rig.pass();
    CHECK(rig.sensors.orders().room_fallback.is_corrected);
    CHECK(rig.used_c() > 21.5F);
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);
    come_and_go(rig, 60, 25.0F);
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);
    rig.chosen_is_good(22.0F);
    rig.minutes(6);
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.sensors.orders().room_fallback.is_corrected);
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 2);
}

TEST_CASE("fallback: switched off, a sensor that comes and goes for a day counts as no change") {
    FallbackRig rig(false);
    rig.pass();
    const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;
    come_and_go(rig, 24 * 60, kRoomC);
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.sensors.orders().room_fallback.is_corrected);
    CHECK(rig.used_c() == kRoomC);
    CHECK(rig.sensors.orders().room_sensor_changes == changes);
}

TEST_CASE("fallback: a sensor that is back teaches again") {
    FallbackRig rig;
    rig.minutes(kLearnMinutes);
    rig.chosen_fails();
    rig.minutes(1);
    rig.chosen_is_good(22.0F);
    rig.minutes(24 * 60);  // the difference is -1 K now
    CHECK_FALSE(rig.active());
    rig.chosen_fails();
    rig.pass();
    REQUIRE(rig.active());
    CHECK(rig.used_c() > 21.5F);
}

}  // namespace
