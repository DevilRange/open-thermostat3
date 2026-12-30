#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include "control_rig.h"
#include "original_behaviour.h"
#include "ot3/fallback_limits.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::ControlRig;
using ot3::test::only;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

struct PushedRig : ControlRig {
    explicit PushedRig(const Deviations& deviations = {}) : ControlRig(deviations) {
        settings.heating.mode = HeatingMode::Heat;
        settings.sensors.room_source = RoomSource::Pushed;
        settings.sensors.outside_source = OutsideSource::Pushed;
        pass();
    }
};

TEST_CASE("settings pass: settings reach the control pass only when something has changed") {
    PushedRig rig;
    const std::uint32_t revision = rig.sensors.orders().revision;
    rig.settings.heating.room_setpoint_c = 25.0F;
    rig.settings.hot_water.setpoint_c = 48.0F;
    rig.push_room(20.0F);
    rig.pass();
    CHECK(rig.sensors.orders().revision == revision);
    CHECK(rig.link_state.room_target_c == 21.0F);
    rig.change_settings();
    rig.pass();
    CHECK(rig.sensors.orders().revision == revision + 1);
    CHECK(rig.link_state.room_target_c == 25.0F);
    CHECK(rig.sensors.orders().hot_water.setpoint_c == 48.0F);
}

TEST_CASE("settings pass: every room source") {
    ControlRig rig;
    rig.readings.ble = {.ready = true, .good = true, .value_c = 18.0F};
    rig.sensors.external().report(rig.now_ms, 19.0F);
    rig.passes(8);
    CHECK(rig.room().raw_c == doctest::Approx(20.0).epsilon(0.0001));
    rig.settings.sensors.room_source = RoomSource::Ble;
    rig.change_settings();
    rig.pass();
    CHECK(rig.room().raw_c == 18.0F);
    rig.settings.sensors.room_source = RoomSource::External;
    rig.change_settings();
    rig.pass();
    CHECK(rig.room().raw_c == 19.0F);
    rig.settings.sensors.room_source = RoomSource::Pushed;
    rig.change_settings();
    rig.pass();
    CHECK(rig.room().raw_c == 19.0F);  // the old value until the new source has one
    rig.push_room(21.0F);
    rig.pass();
    CHECK(rig.room().raw_c == 21.0F);
}

TEST_CASE("settings pass: a source number that does not exist changes nothing, as in the original") {
    for (const Deviations& deviations : {Deviations{}, as_the_original()}) {
        PushedRig rig(deviations);
        rig.passes_with_room(2, 20.0F);
        rig.settings.sensors.room_source = static_cast<RoomSource>(9);
        rig.change_settings();
        rig.passes(20, fallback::kHourMs);
        CHECK(rig.room().raw_c == 20.0F);
        CHECK_FALSE(rig.room().failed);
    }
}

TEST_CASE("settings pass: offsets, and which one wins for the external sensor") {
    ControlRig rig;
    SensorSettings& sensors = rig.settings.sensors;
    sensors.room_source = RoomSource::External;
    sensors.room_offset_steps = 2;
    sensors.outside_offset_steps = 10;
    rig.pass();
    CHECK(rig.sensors.external().offset() == 0.1F);
    sensors.outside_source = OutsideSource::External;
    rig.change_settings();
    rig.pass();
    CHECK(rig.sensors.external().offset() == 0.5F);
    sensors.outside_offset_steps = 127;  // beyond 6.3 K: the room offset stays
    rig.change_settings();
    rig.pass();
    CHECK(rig.sensors.external().offset() == 0.1F);
    sensors.room_offset_steps = -128;
    rig.change_settings();
    rig.pass();
    CHECK(rig.sensors.external().offset() == 0.1F);
    sensors.room_source = RoomSource::Builtin;
    sensors.room_offset_steps = -4;
    rig.change_settings();
    rig.pass();
    CHECK(rig.sensors.builtin().offset() == -0.2F);
}

TEST_CASE("settings pass: the fault settings reach the external sensor") {
    ControlRig rig;
    rig.settings.sensors.room_source = RoomSource::External;
    rig.settings.sensors.fault_change_threshold_k = 5.0F;
    rig.settings.sensors.fault_count_ignore = 0;
    rig.pass();
    rig.sensors.external().report(rig.now_ms, 20.0F);
    rig.sensors.external().report(rig.now_ms, 24.0F);
    rig.pass();
    CHECK(rig.room().raw_c == 24.0F);
    rig.sensors.external().report(rig.now_ms, 30.0F);
    rig.pass();
    CHECK(rig.room().failed);
}

TEST_CASE("settings pass: weather services, their limits and the feels-like value") {
    struct Service {
        OutsideSource source;
        WeatherReport& (SettingsPass::*report)();
        std::uint32_t limit_ms;
    };
    for (const Service& service :
         {Service{OutsideSource::Diyless, &SettingsPass::diyless_weather, fallback::kDiylessWeatherLimitMs},
          Service{OutsideSource::WeatherApi, &SettingsPass::weather_api, fallback::kWeatherServiceLimitMs},
          Service{OutsideSource::OpenWeatherMap, &SettingsPass::open_weather_map, fallback::kWeatherServiceLimitMs}}) {
        ControlRig rig(only(&Deviations::outside_expires));  // so that all three services are asked
        rig.settings.sensors.outside_source = service.source;
        rig.pass();
        CHECK(std::isnan(rig.sensors.orders().outside_c));
        (rig.sensors.*service.report)().take(rig.now_ms, 7.0F, 3.0F);
        rig.pass(service.limit_ms);
        CHECK(rig.sensors.orders().outside_c == 7.0F);
        rig.settings.sensors.use_feels_like = true;
        rig.pass(0);
        CHECK(rig.sensors.orders().outside_c == 3.0F);
        rig.pass(1);
        CHECK(std::isnan(rig.sensors.orders().outside_c));
    }
}

TEST_CASE("B11: the boiler's 0.0 counts only if this boiler is known to have a sensor") {
    ControlRig rig;
    rig.readings.boiler = {.value_c = 0.0F, .valid = true, .usable = true, .has_sensor = false};
    rig.pass();
    CHECK(std::isnan(rig.sensors.orders().outside_c));
    CHECK(std::isnan(rig.sensors.orders().curve_outside.value_c));
    rig.readings.boiler.has_sensor = true;
    rig.pass();
    CHECK(rig.sensors.orders().outside_c == 0.0F);
    CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Live);
}

TEST_CASE("8.4: after the loss of the outside value Hybrid sees it at once, the curve 4 hours later") {
    PushedRig rig;
    CHECK(rig.sensors.pushed_outside().push(rig.now_ms, 7.0F) == PushResult::Taken);
    rig.pass();
    CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Live);
    rig.pass(960'000);
    CHECK(std::isnan(rig.sensors.orders().outside_c));
    CHECK(rig.sensors.orders().curve_outside.value_c == 7.0F);
    CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Last);
    rig.pass(14'400'000);
    CHECK(rig.sensors.orders().curve_outside.value_c == 0.0F);
    CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Assumed);

    PushedRig unbridged(only(&Deviations::outside_expires));
    unbridged.passes(2, fallback::kHourMs);
    CHECK(std::isnan(unbridged.sensors.orders().curve_outside.value_c));
    CHECK(unbridged.sensors.orders().curve_outside.origin == CurveOutside::Origin::None);
}

TEST_CASE("8.4: the curve goes on after a loss without help of another fix") {
    Deviations with_expiry = only(&Deviations::outside_loss_bridged);
    with_expiry.outside_expires = true;
    for (const Deviations& deviations : {only(&Deviations::outside_loss_bridged), with_expiry}) {
        ControlRig rig(deviations);
        rig.settings.sensors.outside_source = OutsideSource::Diyless;
        rig.sensors.diyless_weather().take(rig.now_ms, 7.0F, 7.0F);
        rig.pass();
        rig.sensors.diyless_weather().take(rig.now_ms, kNan, kNan);  // the only loss the original knows here
        rig.pass();
        CHECK(std::isnan(rig.sensors.orders().outside_c));
        CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Last);
        CHECK(rig.sensors.orders().curve_outside.value_c == 7.0F);
        rig.pass(14'400'000);
        CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Assumed);
    }
}

/// 60 days in steps of a minute, across the wrap of the counter.
void check_60_days_without_sensor(ControlRig& rig) {
    constexpr int kMinutes = 60 * 24 * 60;
    REQUIRE(rig.room().failed);
    int changes = 0;
    for (int minute = 0; minute < kMinutes; ++minute) {
        rig.pass(fallback::kMinuteMs);
        changes += rig.requests().heating && rig.controller.flow_setpoint() == 45.0F ? 0 : 1;
    }
    CHECK(changes == 0);
}

TEST_CASE("K12: heating without a sensor has no time limit, and the first good value ends it at once") {
    for (const Deviations& deviations : {Deviations{}, as_the_original()}) {
        ControlRig rig(deviations);
        rig.settings.heating.mode = HeatingMode::Heat;
        rig.settings.heating.heat_on_sensor_failure = true;
        rig.settings.sensors.room_source = RoomSource::External;
        rig.sensors.external().report(rig.now_ms, 25.0F);
        rig.passes(2);
        rig.sensors.external().report(rig.now_ms, -127.0F);
        rig.passes(2);
        check_60_days_without_sensor(rig);
        rig.sensors.external().report(rig.now_ms, 25.0F);
        rig.pass();
        CHECK_FALSE(rig.room().failed);
        CHECK_FALSE(rig.sensors.orders().mode.manual);
        CHECK_FALSE(rig.requests().heating);
    }
    PushedRig pushed;
    pushed.settings.heating.heat_on_sensor_failure = true;
    pushed.change_settings();
    pushed.passes_with_room(2, 25.0F);
    pushed.pass(961'000);
    check_60_days_without_sensor(pushed);
    pushed.passes_with_room(1, 25.0F);
    CHECK_FALSE(pushed.requests().heating);
}

TEST_CASE("K12: manual mode goes on without any limit") {
    PushedRig rig;
    rig.settings.heating.mode = HeatingMode::Manual;
    rig.change_settings();
    rig.passes(5, 24 * fallback::kHourMs);
    CHECK(rig.room().failed);
    CHECK(rig.requests().heating);
    CHECK(rig.controller.flow_setpoint() == 50.0F);
}

TEST_CASE("8.4: a change to a source that never answers keeps the old value, then it is a failure") {
    PushedRig rig;
    rig.passes_with_room(2, 20.0F);
    rig.settings.sensors.room_source = RoomSource::External;
    rig.change_settings();
    rig.pass(1000);
    rig.pass(119'999);
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.room().raw_c == 20.0F);
    CHECK(rig.requests().heating);
    rig.pass(1000);
    CHECK(rig.room().failed);
    CHECK_FALSE(rig.requests().heating);
}

/// The new source has been silent since the start, for longer than its limit, and still gets its full time.
void check_change_to_silent(ControlRig& rig, RoomSource source, int limit_s) {
    rig.passes(1100);
    REQUIRE(rig.room().valid);
    REQUIRE_FALSE(rig.room().failed);
    rig.settings.sensors.room_source = source;
    rig.change_settings();
    rig.passes(limit_s);
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.room().raw_c == doctest::Approx(20.0).epsilon(0.0001));
    rig.passes(2);
    CHECK(rig.room().failed);
}

TEST_CASE("8.4: a change to a pushed source without a value is a failure after 16 minutes, not at once") {
    ControlRig rig;
    check_change_to_silent(rig, RoomSource::Pushed, 960);
}

TEST_CASE("8.4: a change to a dead built-in sensor is a failure after 2 minutes, not at once") {
    ControlRig rig;
    rig.settings.sensors.room_source = RoomSource::Ble;
    rig.readings.ble = {.ready = true, .good = true, .value_c = 20.0F};
    rig.builtin.connected = false;
    check_change_to_silent(rig, RoomSource::Builtin, 120);
}

TEST_CASE("8.4: a failed external sensor is no outside value, the curve goes on with the last one") {
    ControlRig rig;
    rig.settings.sensors.outside_source = OutsideSource::External;
    rig.sensors.external().report(rig.now_ms, 5.0F);
    rig.pass();
    CHECK(rig.sensors.orders().outside_c == 5.0F);
    rig.sensors.external().report(rig.now_ms, -127.0F);
    rig.pass();
    CHECK(std::isnan(rig.sensors.orders().outside_c));
    CHECK(rig.sensors.orders().curve_outside.value_c == 5.0F);
    CHECK(rig.sensors.orders().curve_outside.origin == CurveOutside::Origin::Last);
}

TEST_CASE("settings pass: pushed values are taken only while their source is selected") {
    ControlRig rig;
    PushedTemperature& room = rig.sensors.pushed_room();
    PushedTemperature& outside = rig.sensors.pushed_outside();
    const auto choose = [&rig](RoomSource room_source, OutsideSource outside_source) {
        rig.settings.sensors.room_source = room_source;
        rig.settings.sensors.outside_source = outside_source;
        rig.change_settings();
        rig.pass();
    };
    choose(RoomSource::Builtin, OutsideSource::Boiler);
    CHECK(room.push(rig.now_ms, 25.0F) == PushResult::OtherSource);
    CHECK(outside.push(rig.now_ms, 7.0F) == PushResult::OtherSource);
    choose(RoomSource::Pushed, OutsideSource::Boiler);
    CHECK(room.push(rig.now_ms, 21.0F) == PushResult::Taken);
    CHECK(outside.push(rig.now_ms, 7.0F) == PushResult::OtherSource);
    choose(RoomSource::Builtin, OutsideSource::Pushed);
    CHECK(room.push(rig.now_ms, 22.0F) == PushResult::OtherSource);
    CHECK(outside.push(rig.now_ms, 6.0F) == PushResult::Taken);
    choose(RoomSource::Builtin, OutsideSource::Boiler);
    CHECK(outside.push(rig.now_ms, 6.0F) == PushResult::OtherSource);
}

}  // namespace
