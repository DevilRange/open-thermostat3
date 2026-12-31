// F01: the built-in sensor stands in for a room sensor that has failed (docs/features/F01-sensor-fallback.md).
#include <doctest/doctest.h>

#include "fallback_rig.h"
#include "memory_storage.h"
#include "original_behaviour.h"
#include "ot3/fallback_limits.h"
#include "ot3/settings_storage.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::sensors::usable_address;
using ot3::test::as_the_original;
using ot3::test::FallbackRig;
using ot3::test::FlashInMemory;
using ot3::test::is_near;

TEST_CASE("fallback: off by default, and then the heating is as without it") {
    CHECK_FALSE(SensorSettings{}.fallback_to_builtin);
    FallbackRig rig(false);
    rig.minutes(3);
    rig.chosen_fails();
    rig.pass();
    CHECK(rig.room().failed);
    CHECK_FALSE(rig.active());
    CHECK(rig.used_c() == 21.0F);
}

TEST_CASE("fallback: takes over in the pass in which the chosen sensor fails, without a failure") {
    FallbackRig rig;
    rig.minutes(3);
    const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;
    rig.chosen_fails();
    rig.pass();
    CHECK(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.room().ready);
    CHECK(is_near(rig.used_c(), 23.0));  // nothing learned, no manual offset
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);
    CHECK(rig.sensors.orders().room_fallback.minutes == 0);
    rig.minutes(5);
    CHECK(rig.sensors.orders().room_fallback.minutes == 5);
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);
    rig.builtin.temperature_c = 24.0;
    rig.minutes(1);
    CHECK(is_near(rig.used_c(), 24.0));
}

TEST_CASE("fallback: the learned difference corrects the built-in sensor, before that the manual offset") {
    FallbackRig rig;
    rig.settings.sensors.room_offset_steps = -10;
    rig.minutes(60);
    rig.chosen_fails();
    rig.pass();
    CHECK(is_near(rig.used_c(), 22.5));
    rig.chosen_is_good();
    rig.learn();
    CHECK_FALSE(rig.active());
    rig.chosen_fails();
    rig.pass();
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 21.0));  // no jump
}

TEST_CASE("fallback: learns nothing from the last value of a failed sensor") {
    FallbackRig rig;
    rig.builtin.temperature_c = 22.0;
    rig.minutes(24 * 60);
    rig.chosen_fails();
    constexpr int kFallingMinutes = 15 * 60;
    for (int minute = 1; minute <= kFallingMinutes; ++minute) {
        rig.builtin.temperature_c = 22.0 - (6.0 * minute / kFallingMinutes);
        rig.minutes(1);
    }
    rig.minutes(1);
    CHECK(is_near(rig.used_c(), 15.0));
}

TEST_CASE("fallback: off without a stored entry, but the difference is known when it is switched on (decision 88)") {
    FlashInMemory never_touched;
    ot3::settings::Settings stored;
    CHECK(load_settings(stored, never_touched, {}).none());
    const bool is_on = stored.get<ot3::settings::Id::SensorFallback>();
    CHECK_FALSE(is_on);
    FallbackRig rig(is_on);
    rig.learn();
    rig.chosen_fails();
    rig.pass();
    CHECK(rig.room().failed);
    CHECK_FALSE(rig.active());
    rig.change([](ControlSettings& settings) { settings.sensors.fallback_to_builtin = true; });
    rig.pass();
    CHECK(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(is_near(rig.used_c(), 21.0));  // 23.0 - 2 K
    CHECK(rig.sensors.orders().room_fallback.is_corrected);
}

TEST_CASE("fallback: another Bluetooth address ends it and forgets the difference") {
    FallbackRig rig;
    rig.settings.sensors.ble_address = usable_address("a4:c1:38:01:02:03");
    rig.learn();
    rig.chosen_fails();
    rig.minutes(1);
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 21.0));
    const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;

    rig.change([](ControlSettings& settings) { settings.sensors.ble_address = usable_address("a4:c1:38:01:02:04"); });
    rig.readings.ble = {};  // the new one has said nothing yet
    rig.pass();
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.sensors.orders().room_sensor_changes > changes);
    rig.chosen_is_good(20.0F);
    rig.pass();
    CHECK(rig.used_c() == 20.0F);  // at once, not after 5 minutes
    rig.chosen_fails();
    rig.pass();
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 23.0));  // nothing learned
}

TEST_CASE("fallback: another Bluetooth address is told even without a fallback, and means nothing to other sources") {
    FallbackRig rig(false);
    rig.pass();
    const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;
    rig.change([](ControlSettings& settings) { settings.sensors.ble_address = usable_address("a4:c1:38:01:02:04"); });
    rig.passes(5);
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);

    FallbackRig pushed;
    pushed.settings.sensors.room_source = RoomSource::Pushed;
    pushed.push_room(20.0F);
    pushed.minutes(20);
    CHECK(pushed.active());
    pushed.change(
        [](ControlSettings& settings) { settings.sensors.ble_address = usable_address("a4:c1:38:01:02:04"); });
    pushed.pass();
    CHECK(pushed.active());
}

TEST_CASE("fallback: the manual offset of the external sensor is not used for the built-in one") {
    FallbackRig rig;
    rig.settings.sensors.room_source = RoomSource::External;
    rig.settings.sensors.room_offset_steps = -40;
    rig.sensors.external().report(rig.now_ms, 20.0F);
    rig.minutes(1);
    CHECK_FALSE(rig.active());
    rig.sensors.external().report(rig.now_ms, -127.0F);
    rig.pass();
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 23.0));
}

TEST_CASE("fallback: every other source, when it has reached its own limit") {
    FallbackRig pushed;
    pushed.settings.sensors.room_source = RoomSource::Pushed;
    pushed.pass();
    pushed.push_room(20.0F);
    pushed.passes(960);
    CHECK_FALSE(pushed.active());
    pushed.pass();
    CHECK(pushed.active());

    FallbackRig external;
    external.settings.sensors.room_source = RoomSource::External;
    external.sensors.external().report(external.now_ms, 20.0F);
    external.passes(120);
    CHECK_FALSE(external.active());
    external.pass();
    CHECK(external.active());
}

TEST_CASE("fallback: back after 5 minutes of good values without a break") {
    FallbackRig rig;
    rig.minutes(1);
    rig.chosen_fails();
    rig.minutes(1);
    rig.chosen_is_good(20.0F);
    rig.minutes(4);
    rig.chosen_fails();
    rig.pass();
    rig.chosen_is_good(20.0F);
    rig.pass();
    rig.passes(299);
    CHECK(rig.active());
    const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;
    rig.pass();
    CHECK_FALSE(rig.active());
    CHECK(rig.used_c() == 20.0F);
    CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);
}

TEST_CASE("fallback: a sensor that comes and goes every minute does not flip it") {
    FallbackRig rig;
    rig.minutes(1);
    rig.chosen_fails();
    rig.pass();
    const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;
    for (int i = 0; i < 120; ++i) {
        i % 2 == 0 ? rig.chosen_is_good() : rig.chosen_fails();
        rig.minutes(1);
        CHECK(rig.active());
        CHECK_FALSE(rig.room().failed);
    }
    CHECK(rig.sensors.orders().room_sensor_changes == changes);
}

TEST_CASE("fallback: a good chosen sensor is used at once if the built-in one fails") {
    FallbackRig rig;
    rig.minutes(1);
    rig.chosen_fails();
    rig.minutes(1);
    rig.builtin.connected = false;
    rig.minutes(1);
    rig.chosen_is_good(20.0F);
    rig.minutes(2);  // the built-in one has failed after 120 s, long before the 5 minutes
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.used_c() == 20.0F);
}

TEST_CASE("fallback: both failed is the failure of the original, the first good value of either ends it") {
    for (const bool builtin_first : {false, true}) {
        CAPTURE(builtin_first);
        FallbackRig rig;
        rig.settings.heating.heat_on_sensor_failure = true;
        rig.settings.heating.sensor_failure_setpoint_c = 47.0F;
        rig.minutes(1);
        rig.chosen_fails();
        rig.minutes(1);
        CHECK_FALSE(rig.room().failed);
        rig.builtin.connected = false;
        rig.minutes(3);
        CHECK(rig.room().failed);
        CHECK_FALSE(rig.active());
        CHECK(rig.controller.flow_setpoint() == 47.0F);
        if (builtin_first) {
            rig.builtin.connected = true;
            rig.passes(18);
        } else {
            rig.chosen_is_good(20.0F);
            rig.pass();
        }
        CHECK_FALSE(rig.room().failed);
        CHECK(rig.active() == builtin_first);
    }
}

TEST_CASE("fallback: a built-in sensor that never answered is not used, a real 0.0 is") {
    FallbackRig absent;
    absent.builtin.connected = false;
    absent.minutes(5);
    absent.chosen_fails();
    absent.minutes(5);
    CHECK_FALSE(absent.active());
    CHECK(absent.room().failed);
    CHECK(absent.used_c() == 21.0F);  // never the 0.0 of a sensor without a value

    FallbackRig freezing;
    freezing.builtin.temperature_c = 0.0;
    freezing.minutes(1);
    freezing.chosen_fails();
    freezing.pass();
    CHECK(freezing.active());
    CHECK(is_near(freezing.used_c(), 0.0));
}

TEST_CASE("fallback: right after a restart it waits for the chosen sensor to be good or failed") {
    FallbackRig rig;
    rig.readings.ble = {};
    rig.minutes(2);
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.room().valid);
    rig.readings.ble = {.ready = true};  // nothing for 180 s (B118)
    rig.pass();
    CHECK(rig.active());
    CHECK(rig.room().valid);
    CHECK(is_near(rig.used_c(), 23.0));
}

TEST_CASE("fallback: switched off while it is active, the failure of the chosen sensor shows at once") {
    FallbackRig rig;
    rig.minutes(1);
    rig.chosen_fails();
    rig.minutes(1);
    rig.change([](ControlSettings& settings) { settings.sensors.fallback_to_builtin = false; });
    rig.pass();
    CHECK_FALSE(rig.active());
    CHECK(rig.room().failed);
    rig.change([](ControlSettings& settings) { settings.sensors.fallback_to_builtin = true; });
    rig.pass();
    CHECK(rig.active());
    CHECK(rig.sensors.orders().room_fallback.minutes == 0);
}

TEST_CASE("fallback: another source or the built-in one chosen while it is active") {
    FallbackRig rig;
    rig.minutes(1);
    rig.chosen_fails();
    rig.minutes(1);
    rig.change([](ControlSettings& settings) { settings.sensors.room_source = RoomSource::Pushed; });
    rig.pass();
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.room().failed);
    rig.push_room(20.0F);
    rig.pass();
    CHECK(rig.used_c() == 20.0F);  // at once, not after 5 minutes
    rig.change([](ControlSettings& settings) { settings.sensors.room_source = RoomSource::Builtin; });
    rig.builtin.connected = false;
    rig.minutes(3);
    CHECK_FALSE(rig.active());
    CHECK(rig.room().failed);
}

TEST_CASE("fallback: a source number that does not exist ends it, the value stays") {
    FallbackRig rig;
    rig.minutes(1);
    rig.chosen_fails();
    rig.minutes(1);
    CHECK(rig.active());
    rig.change([](ControlSettings& settings) { settings.sensors.room_source = static_cast<RoomSource>(9); });
    rig.minutes(10);
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(is_near(rig.used_c(), 23.0));
}

TEST_CASE("fallback: across the wrap of the counter") {
    FallbackRig rig(true, {}, std::uint32_t{0} - (4 * fallback::kMinuteMs));
    rig.minutes(1);
    rig.chosen_fails();
    rig.minutes(1);
    CHECK(rig.active());
    rig.chosen_is_good(20.0F);
    rig.pass();
    rig.passes(299);
    CHECK(rig.active());
    CHECK(rig.sensors.orders().room_fallback.minutes == 5);  // 359 s
    rig.pass();
    CHECK_FALSE(rig.active());
}

TEST_CASE("fallback: filter and integral go on, in every algorithm") {
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::ConstantFlow, Algorithm::Hybrid}) {
        CAPTURE(static_cast<int>(algorithm));
        FallbackRig rig;
        rig.settings.heating.algorithm = algorithm;
        rig.hybrid.flow_c = 40.0F;
        rig.learn();
        const float flow_c = rig.controller.flow_setpoint();
        const float room_c = rig.controller.room().value();
        const float integral = rig.controller.pid().integral();
        rig.chosen_fails();
        rig.passes(3);
        CHECK(rig.active());
        CHECK(is_near(rig.controller.room().value(), static_cast<double>(room_c)));
        CHECK(rig.controller.flow_setpoint() == doctest::Approx(static_cast<double>(flow_c)).epsilon(0.02));
        CHECK(rig.controller.pid().integral() == doctest::Approx(static_cast<double>(integral)).epsilon(0.02));
        CHECK(rig.requests().heating);
    }
}

TEST_CASE("fallback: works without F04, because it reads the built-in sensor itself") {
    Deviations deviations;
    deviations.builtin_always_read = false;
    FallbackRig rig(true, deviations);
    rig.minutes(1);
    CHECK(rig.builtin.reads > 0);
    rig.chosen_fails();
    rig.pass();
    CHECK(rig.active());
}

TEST_CASE("fallback: the original has nothing of it") {
    FallbackRig rig(false, as_the_original());
    rig.minutes(1);
    rig.chosen_fails();
    rig.minutes(1);
    CHECK(rig.builtin.starts == 0);
    CHECK(rig.room().failed);
}

}  // namespace
