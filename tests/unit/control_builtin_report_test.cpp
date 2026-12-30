// F04: the built-in sensor is read and reported all the time (docs/features/F04-report-built-in-sensor.md).
#include <doctest/doctest.h>

#include "control_rig.h"
#include "original_behaviour.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::ControlRig;
using ot3::test::only;

struct PushedRig : ControlRig {
    explicit PushedRig(const Deviations& deviations = {}) : ControlRig(deviations) {
        settings.heating.mode = HeatingMode::Heat;
        settings.sensors.room_source = RoomSource::Pushed;
        pass();
    }
};

TEST_CASE("F04: the original polls the built-in sensor only while it is chosen") {
    PushedRig rig(as_the_original());
    rig.passes(30);
    CHECK(rig.builtin.starts == 0);
    CHECK_FALSE(rig.sensors.orders().builtin_c.has_value());
    rig.settings.sensors.room_source = RoomSource::Builtin;
    rig.change_settings();
    rig.passes(8);
    CHECK(rig.builtin.reads == 1);
    CHECK(rig.sensors.orders().builtin_c.has_value());
    rig.settings.sensors.room_source = RoomSource::Pushed;
    rig.change_settings();
    rig.passes(30);
    CHECK(rig.builtin.reads == 1);
    CHECK_FALSE(rig.sensors.orders().builtin_c.has_value());
}

TEST_CASE("F04: the built-in sensor is polled in the rhythm of the original, whatever source is chosen") {
    ControlRig chosen;
    chosen.pass();
    PushedRig other(only(&Deviations::builtin_always_read));
    for (int i = 0; i < 100; ++i) {
        chosen.pass();
        other.pass();
        CHECK(chosen.builtin.starts == other.builtin.starts);
        CHECK(chosen.builtin.reads == other.builtin.reads);
    }
    CHECK(other.builtin.reads == 8);
}

TEST_CASE("F04: reported with its offset whatever source is chosen, and not when it has failed") {
    PushedRig rig;
    rig.settings.sensors.room_offset_steps = 20;
    rig.change_settings();
    rig.builtin.temperature_c = 24.0;
    rig.pass();
    CHECK_FALSE(rig.sensors.orders().builtin_c.has_value());  // nothing measured yet
    rig.passes(20);
    CHECK(rig.sensors.orders().builtin_c.value_or(0.0F) == doctest::Approx(25.0).epsilon(0.0001));
    rig.settings.sensors.room_source = RoomSource::External;  // the setting is the offset of that one now
    rig.change_settings();
    rig.pass();
    CHECK(rig.sensors.orders().builtin_c.value_or(0.0F) == doctest::Approx(24.0).epsilon(0.0001));
    rig.settings.sensors.room_source = RoomSource::Builtin;
    rig.change_settings();
    rig.passes(20);
    CHECK(rig.sensors.orders().builtin_c.value_or(0.0F) == doctest::Approx(25.0).epsilon(0.0001));
    CHECK(rig.room().raw_c == rig.sensors.orders().builtin_c.value_or(0.0F));
    rig.settings.sensors.room_source = RoomSource::Pushed;
    rig.change_settings();
    rig.builtin.connected = false;
    rig.passes(100);
    CHECK(rig.sensors.orders().builtin_c.value_or(0.0F) == doctest::Approx(25.0).epsilon(0.0001));
    rig.passes(30);
    CHECK_FALSE(rig.sensors.orders().builtin_c.has_value());
}

/// The room temperature in the first pass after the change from the pushed one to the built-in one.
float first_room_after_change(PushedRig& rig, std::int8_t offset_steps) {
    rig.builtin.temperature_c = 23.5;
    rig.passes(20);
    rig.settings.sensors.room_source = RoomSource::Builtin;
    rig.settings.sensors.room_offset_steps = offset_steps;
    rig.change_settings();
    rig.pass();
    return rig.room().raw_c;
}

TEST_CASE("F04: as soon as the built-in sensor is the source, its value has the present offset") {
    PushedRig rig;
    CHECK(first_room_after_change(rig, -30) == doctest::Approx(22.0).epsilon(0.0001));
    CHECK(rig.sensors.orders().builtin_c == rig.room().raw_c);
    rig.settings.sensors.room_offset_steps = 0;  // while it is the source: from the next measurement on, as before
    rig.change_settings();
    rig.pass();
    CHECK(rig.room().raw_c == doctest::Approx(22.0).epsilon(0.0001));
    rig.passes(20);
    CHECK(rig.room().raw_c == doctest::Approx(23.5).epsilon(0.0001));

    Deviations without_f04;
    without_f04.builtin_always_read = false;
    PushedRig read_for_fallback(without_f04);
    read_for_fallback.settings.sensors.fallback_to_builtin = true;
    read_for_fallback.change_settings();
    CHECK(first_room_after_change(read_for_fallback, -30) == doctest::Approx(22.0).epsilon(0.0001));
}

TEST_CASE("F04: nothing measured yet at the change, so no value made of the offset alone") {
    PushedRig rig(only(&Deviations::builtin_always_read));
    rig.settings.sensors.room_source = RoomSource::Builtin;
    rig.settings.sensors.room_offset_steps = -30;
    rig.change_settings();
    rig.pass();
    CHECK(rig.room().raw_c == 0.0F);  // as the original in its first seconds (H3)
}

TEST_CASE("F04: without it the value of before counts until the next measurement, as in the original") {
    PushedRig rig(as_the_original());
    CHECK(first_room_after_change(rig, 0) == 0.0F);
    rig.passes(20);
    CHECK(rig.room().raw_c == doctest::Approx(23.5).epsilon(0.0001));
    rig.settings.sensors.room_source = RoomSource::Pushed;
    rig.change_settings();
    CHECK(first_room_after_change(rig, -30) == doctest::Approx(23.5).epsilon(0.0001));
}

TEST_CASE("F04: never used for control while another source is chosen") {
    PushedRig with;
    Deviations without_f04;
    without_f04.builtin_always_read = false;
    PushedRig without(without_f04);
    const auto same = [&with, &without] {
        CHECK(with.room().raw_c == without.room().raw_c);
        CHECK(with.room().ready == without.room().ready);
        CHECK(with.room().failed == without.room().failed);
        CHECK(with.requests().heating == without.requests().heating);
        CHECK(with.controller.flow_setpoint() == without.controller.flow_setpoint());
    };
    for (int i = 0; i < 1500; ++i) {  // the source gives values, stops and fails, and gives values again
        with.builtin.temperature_c = -30.0 + (i % 150);
        with.builtin.connected = i % 400 < 300;
        for (PushedRig* rig : {&with, &without}) {
            if (i < 100 || i > 1300) {
                rig->push_room(19.0F + (static_cast<float>(i % 10) * 0.1F));
            }
            rig->pass();
        }
        same();
    }
    CHECK(with.builtin.reads > 0);
    CHECK(without.builtin.reads == 0);
}

}  // namespace
