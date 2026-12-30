// Decision 68: a start without Bluetooth, MQTT and weather services. A room sensor that needs them has failed from the
// first second, and the built-in one stands in; the heating curve does not wait for them (docs/design-decisions.md).
#include <doctest/doctest.h>

#include <array>
#include <cmath>

#include "control_rig.h"
#include "ot3/fallback_limits.h"

namespace {

using namespace ot3::control;
using ot3::test::ControlRig;

constexpr float kFailSafeFlowC = 47.0F;
constexpr int kBuiltinLimitPasses = 120;  ///< 01, 8.4: 2 minutes without a value

/// Mode heat, target 22.0, `sensorFallback` off, 47 degrees if the sensor fails. The built-in sensor measures 18.0.
struct LeftOutRig : ControlRig {
    explicit LeftOutRig(RoomSource source, bool left_out = true, std::uint32_t start_ms = 5000)
        : ControlRig({}, start_ms) {
        settings.heating.mode = HeatingMode::Heat;
        settings.heating.room_setpoint_c = 22.0F;
        settings.heating.heat_on_sensor_failure = true;
        settings.heating.sensor_failure_setpoint_c = kFailSafeFlowC;
        settings.sensors.room_source = source;
        settings.sensors.network_sources_left_out = left_out;
        builtin.temperature_c = 18.0;
    }
    void minutes(int count) { passes(count * 60); }
    /// Passes until the built-in sensor stands in, at most a minute.
    int passes_until_active() {
        int count = 0;
        while (!active() && count < 60) {
            pass();
            ++count;
        }
        return count;
    }
    [[nodiscard]] bool active() const { return sensors.orders().room_fallback.active; }
    [[nodiscard]] float used_c() const { return room().raw_c; }
};

/// The heating curve with an outside temperature that never comes, and the built-in sensor for the room.
struct CurveRig : LeftOutRig {
    CurveRig(OutsideSource source, bool left_out) : LeftOutRig(RoomSource::Builtin, left_out) {
        settings.heating.algorithm = Algorithm::Curve;
        settings.sensors.outside_source = source;
    }
};

constexpr std::array kNetworkSources{OutsideSource::Pushed, OutsideSource::WeatherApi, OutsideSource::OpenWeatherMap};

bool is_near(float value, double expected) {
    return std::fabs(static_cast<double>(value) - expected) < 0.01;
}

/// What page, boiler and room see of it.
void check_same(const LeftOutRig& one, const LeftOutRig& other) {
    CHECK(one.active() == other.active());
    CHECK(one.used_c() == other.used_c());
    CHECK(one.room().ready == other.room().ready);
    CHECK(one.room().valid == other.room().valid);
    CHECK(one.room().failed == other.room().failed);
    CHECK(one.sensors.orders().room_sensor_changes == other.sensors.orders().room_sensor_changes);
    CHECK(one.sensors.orders().room_fallback.minutes == other.sensors.orders().room_fallback.minutes);
    CHECK(one.requests().heating == other.requests().heating);
    CHECK(one.controller.flow_setpoint() == other.controller.flow_setpoint());
}

TEST_CASE("left out: the built-in sensor stands in from its first value on, although sensorFallback is off") {
    for (const RoomSource source : {RoomSource::Ble, RoomSource::Pushed}) {
        CAPTURE(static_cast<int>(source));
        LeftOutRig rig(source);
        rig.pass();
        const std::uint32_t changes = rig.sensors.orders().room_sensor_changes;
        CHECK(rig.passes_until_active() <= 10);
        CHECK(is_near(rig.used_c(), 18.0));
        CHECK_FALSE(rig.room().failed);
        rig.minutes(60);
        CHECK(rig.active());
        CHECK(rig.requests().heating);
        CHECK_FALSE(rig.sensors.orders().mode.manual);  // by the measured room, not with the 47 degrees
        CHECK(rig.sensors.orders().room_sensor_changes == changes + 1);
        rig.builtin.temperature_c = 25.0;
        rig.minutes(60);
        CHECK(is_near(rig.used_c(), 25.0));
        CHECK_FALSE(rig.requests().heating);
    }
}

TEST_CASE("left out: before the first value of the built-in sensor nothing heats and there is no room value") {
    for (const RoomSource source : {RoomSource::Ble, RoomSource::Pushed}) {
        CAPTURE(static_cast<int>(source));
        LeftOutRig rig(source);
        rig.pass();
        int passes = 0;
        for (; !rig.active() && passes < 60; ++passes) {
            CHECK_FALSE(rig.room().valid);
            CHECK_FALSE(rig.room().failed);
            CHECK_FALSE(rig.requests().heating);
            rig.pass();
        }
        CHECK(passes > 0);
        CHECK(rig.active());
    }
}

TEST_CASE("left out: with a built-in sensor that never answers the fail-safe acts after its 2 minutes") {
    for (const RoomSource source : {RoomSource::Ble, RoomSource::Pushed}) {
        for (const bool heats : {false, true}) {
            CAPTURE(static_cast<int>(source));
            CAPTURE(heats);
            LeftOutRig rig(source);
            rig.settings.heating.heat_on_sensor_failure = heats;
            rig.builtin.connected = false;
            for (int i = 0; i < kBuiltinLimitPasses; ++i) {
                rig.pass();
                CHECK_FALSE(rig.room().failed);
                CHECK_FALSE(rig.requests().heating);
            }
            rig.passes(2);
            CHECK(rig.room().failed);
            CHECK_FALSE(rig.room().valid);
            CHECK_FALSE(rig.active());
            CHECK(rig.requests().heating == heats);
            if (heats) {
                CHECK(rig.controller.flow_setpoint() == kFailSafeFlowC);
            }
            rig.builtin.connected = true;
            rig.minutes(1);
            CHECK(rig.active());
            CHECK_FALSE(rig.room().failed);
        }
    }
}

TEST_CASE("left out: a built-in sensor that dies later is the failure of both") {
    LeftOutRig rig(RoomSource::Ble);
    rig.minutes(5);
    CHECK(rig.active());
    rig.builtin.connected = false;
    rig.minutes(1);
    CHECK_FALSE(rig.room().failed);
    rig.minutes(2);
    CHECK(rig.room().failed);
    CHECK(rig.controller.flow_setpoint() == kFailSafeFlowC);
}

TEST_CASE("left out: a value by HTTP takes over after 5 minutes, or at once if nothing stands in") {
    LeftOutRig rig(RoomSource::Pushed);
    rig.minutes(2);
    CHECK(rig.active());
    rig.push_room(20.0F);
    rig.pass();
    rig.passes(299);
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 18.0));
    rig.pass();
    CHECK_FALSE(rig.active());
    CHECK(rig.used_c() == 20.0F);
    rig.minutes(17);  // 16 minutes without another one: failed as always
    CHECK(rig.active());
    CHECK(is_near(rig.used_c(), 18.0));

    LeftOutRig broken(RoomSource::Pushed);
    broken.builtin.connected = false;
    broken.minutes(5);
    CHECK(broken.room().failed);
    broken.push_room(20.0F);
    broken.pass();
    CHECK_FALSE(broken.room().failed);
    CHECK(broken.used_c() == 20.0F);
}

TEST_CASE("left out: mode off never heats, neither with the built-in sensor nor without any (B02)") {
    for (const RoomSource source : {RoomSource::Ble, RoomSource::Pushed}) {
        for (const bool connected : {false, true}) {
            CAPTURE(static_cast<int>(source));
            CAPTURE(connected);
            LeftOutRig rig(source);
            rig.settings.heating.mode = HeatingMode::Off;
            rig.builtin.connected = connected;
            rig.builtin.temperature_c = 5.0;
            int heated = 0;
            for (int i = 0; i < 600; ++i) {
                rig.pass();
                heated += rig.requests().heating ? 1 : 0;
            }
            CHECK(heated == 0);
            CHECK(rig.room().failed != connected);
        }
    }
}

TEST_CASE("left out: nothing changes for the built-in and the external sensor") {
    for (const RoomSource source : {RoomSource::Builtin, RoomSource::External}) {
        for (const bool falls_back : {false, true}) {
            CAPTURE(static_cast<int>(source));
            CAPTURE(falls_back);
            LeftOutRig rig(source);
            LeftOutRig full(source, false);
            for (LeftOutRig* each : {&rig, &full}) {
                each->settings.sensors.fallback_to_builtin = falls_back;
            }
            for (int second = 0; second < 30 * 60; ++second) {
                for (LeftOutRig* each : {&rig, &full}) {
                    if (second >= 60 && second < 600) {
                        each->sensors.external().report(each->now_ms, 20.0F);
                    }
                    each->builtin.connected = second < 1200;
                    each->pass();
                }
                check_same(rig, full);
            }
            CHECK(rig.room().failed);
        }
    }
}

TEST_CASE("left out: with sensorFallback on it is the same as with it off") {
    for (const RoomSource source : {RoomSource::Ble, RoomSource::Pushed}) {
        CAPTURE(static_cast<int>(source));
        LeftOutRig off(source);
        LeftOutRig on(source);
        on.settings.sensors.fallback_to_builtin = true;
        for (int second = 0; second < 10 * 60; ++second) {
            off.pass();
            on.pass();
            check_same(off, on);
        }
        CHECK(on.active());
    }
}

TEST_CASE("left out: in a full start a silent sensor still gets its time, and nobody stands in") {
    LeftOutRig rig(RoomSource::Pushed, false);
    rig.minutes(15);
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK_FALSE(rig.requests().heating);
    rig.minutes(2);
    CHECK(rig.room().failed);
    CHECK_FALSE(rig.active());
}

TEST_CASE("left out: another choice in this start counts at once, in both directions") {
    LeftOutRig rig(RoomSource::Ble);
    rig.minutes(2);
    CHECK(rig.active());
    rig.settings.sensors.room_source = RoomSource::Builtin;
    rig.change_settings();
    rig.pass();
    CHECK_FALSE(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(is_near(rig.used_c(), 18.0));
    rig.settings.sensors.room_source = RoomSource::Pushed;
    rig.change_settings();
    rig.pass();
    CHECK(rig.active());
    CHECK_FALSE(rig.room().failed);
}

TEST_CASE("left out: the heating curve works with 0 degrees at once, also if the unit crashes every 9 minutes") {
    for (const OutsideSource source : kNetworkSources) {
        CAPTURE(static_cast<int>(source));
        for (int start = 0; start < 3; ++start) {
            CurveRig rig(source, true);
            int without_room = 0;
            for (int second = 0; second < 9 * 60; ++second) {
                rig.pass();
                CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Assumed);
                CHECK(rig.sensors.orders().curve_outside.value_c == fallback::kCurveSubstituteC);
                CHECK(rig.requests().heating == rig.room().valid);
                without_room += rig.room().valid ? 0 : 1;
            }
            CHECK(without_room <= 10);
        }
    }
}

TEST_CASE("left out: in a full start the heating curve waits for the first value of its source as always") {
    for (const OutsideSource source : kNetworkSources) {
        CAPTURE(static_cast<int>(source));
        CurveRig rig(source, false);
        rig.minutes(14);
        CHECK(rig.room().valid);
        CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::None);
        CHECK_FALSE(rig.requests().heating);
        rig.minutes(3);
        CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Assumed);
        CHECK(rig.requests().heating);
    }
}

TEST_CASE("left out: the wired outside sensor still gets its time, and that of the boiler no substitute") {
    for (const OutsideSource source : {OutsideSource::External, OutsideSource::BoilerDefault}) {
        CAPTURE(static_cast<int>(source));
        CurveRig rig(source, true);
        CurveRig full(source, false);
        for (int second = 0; second < 30 * 60; ++second) {
            rig.pass();
            full.pass();
            CHECK(rig.sensors.orders().curve_outside.origin == full.sensors.orders().curve_outside.origin);
            check_same(rig, full);
        }
    }
}

TEST_CASE("left out: an outside temperature by HTTP counts for the curve, and is held when it stops") {
    CurveRig rig(OutsideSource::Pushed, true);
    rig.minutes(1);
    (void)rig.sensors.pushed_outside().push(rig.now_ms, -7.0F);
    rig.pass();
    CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Live);
    CHECK(rig.sensors.orders().curve_outside.value_c == -7.0F);
    rig.minutes(17);
    CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Last);
    CHECK(rig.sensors.orders().curve_outside.value_c == -7.0F);
}

TEST_CASE("left out: 60 days, across the wrap of the counter") {
    LeftOutRig rig(RoomSource::Ble, true, std::uint32_t{0} - (30 * fallback::kMinuteMs));
    rig.minutes(1);
    CHECK(rig.active());
    int faults = 0;
    constexpr int kMinutes = 60 * 24 * 60;
    for (int minute = 0; minute < kMinutes; ++minute) {
        rig.pass(fallback::kMinuteMs);
        faults += rig.active() && !rig.room().failed && rig.requests().heating ? 0 : 1;
    }
    CHECK(faults == 0);
}

}  // namespace
