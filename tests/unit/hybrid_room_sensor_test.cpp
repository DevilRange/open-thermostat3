// B71: the whole way of the room value to Hybrid, with the settings pass, the control pass and its filter.
#include <doctest/doctest.h>

#include "control_rig.h"
#include "hybrid_fixes.h"
#include "ot3/hybrid_algorithm.h"

namespace {

using namespace ot3::control;
using ot3::hybrid::HybridDeviations;
using ot3::sensors::usable_address;
using ot3::test::ControlRig;

/// Hybrid heats with a Bluetooth thermometer that says 21.0. The built-in sensor says 18.0 and may stand in for it.
struct SensorRig : ControlRig {
    explicit SensorRig(const HybridDeviations& deviations = {}) : algorithm({}, deviations) {
        settings.heating.mode = HeatingMode::Heat;
        settings.heating.algorithm = Algorithm::Hybrid;
        settings.heating.room_setpoint_c = 22.0F;
        settings.sensors.room_source = RoomSource::Ble;
        settings.sensors.ble_address = usable_address("a4:c1:38:01:02:03");
        settings.sensors.fallback_to_builtin = true;
        builtin.temperature_c = 18.0;
        says(21.0F);
        seconds(60);
    }
    void says(float room_c) { readings.ble = {.ready = true, .good = true, .value_c = room_c}; }
    void fails() { readings.ble.good = false; }
    void take_another_thermometer() {
        settings.sensors.ble_address = usable_address("a4:c1:38:01:02:04");
        change_settings();
    }
    /// True if Hybrid has seen an open window in one of them.
    bool seconds(int count) {
        bool found = false;
        for (int i = 0; i < count; ++i) {
            pass();
            const HybridRequest& request = hybrid.last_request.value();
            const ot3::hybrid::Inputs inputs{
                .room_sensor = request.room_sensor,
                .now_ms = request.now_ms,
                .room_c = request.room_c,
                .target_c = request.target_c,
                .outside_c = 5.0F,
                .boiler = {.ch_active = true},
                .heating_enabled = request.heating_enabled,
                .heat_pump_likely = false,
            };
            found = algorithm.step(inputs).window_open || found;
        }
        return found;
    }
    [[nodiscard]] ot3::hybrid::RoomSensorNumber sensor() const { return hybrid.last_request.value().room_sensor; }

    ot3::hybrid::Algorithm algorithm;
};

TEST_CASE("B71: Hybrid is told when the room value comes from another sensor") {
    SensorRig rig;
    const ot3::hybrid::RoomSensorNumber chosen = rig.sensor();
    SUBCASE("not when the same one says something else or another setting changes") {
        rig.says(17.0F);
        rig.settings.heating.room_setpoint_c = 20.0F;
        rig.change_settings();
        rig.seconds(60);
        CHECK(rig.sensor() == chosen);
    }
    SUBCASE("the built-in one stands in, until the chosen one is back") {
        rig.fails();
        rig.seconds(1);
        const ot3::hybrid::RoomSensorNumber stand_in = rig.sensor();
        CHECK(stand_in != chosen);
        rig.seconds(60);
        CHECK(rig.sensor() == stand_in);
        rig.says(21.0F);
        rig.seconds(301);
        CHECK(rig.sensor() != stand_in);
    }
    SUBCASE("another Bluetooth thermometer") {
        rig.take_another_thermometer();
        rig.seconds(1);
        CHECK(rig.sensor() != chosen);
    }
    SUBCASE("another source") {
        rig.settings.sensors.room_source = RoomSource::Builtin;
        rig.change_settings();
        rig.seconds(1);
        CHECK(rig.sensor() != chosen);
    }
}

TEST_CASE("B71: a colder sensor that takes over is no open window") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        SensorRig rig(is_fixed ? HybridDeviations{} : ot3::test::kHybridOriginal);
        SUBCASE("the built-in one for a failed one") {
            rig.fails();
        }
        SUBCASE("another Bluetooth thermometer") {
            rig.take_another_thermometer();
            rig.says(18.0F);
        }
        CHECK(rig.seconds(1800) == !is_fixed);
    }
}

TEST_CASE("B71: another sensor ends the pause of an open window at once") {
    SensorRig rig;
    rig.says(12.0F);
    CHECK(rig.seconds(60));
    CHECK(rig.algorithm.result().window_open);
    SUBCASE("the built-in one for a failed one") {
        rig.fails();
    }
    SUBCASE("another Bluetooth thermometer") {
        rig.take_another_thermometer();
    }
    CHECK_FALSE(rig.seconds(1));
}

}  // namespace
