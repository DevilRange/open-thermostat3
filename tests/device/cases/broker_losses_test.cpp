// What the broker is told when something falls silent: the boiler, or whoever sends a temperature by MQTT. The unit
// with its real client; times and values from specs/02 (4.12), specs/01 (8.5, PUSH_LIMIT) and specs/03d (4.3).
#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "cases/broker_rig.h"

namespace {

using ot3::board::now_ms;
using ot3::control::PushResult;
using ot3::device_test::BrokerRig;
using ot3::settings::Id;
using Origin = ot3::control::CurveOutside::Origin;

constexpr std::string_view kState = "/stat/things/thermostat/properties";
constexpr std::string_view kAvailability = "/avail";
constexpr std::uint32_t kStatePeriodMs = 5'000;

/// Whether the last message on the topic holds this piece of JSON.
bool tells(const BrokerRig& rig, std::string_view topic_end, std::string_view piece) {
    return rig.broker.last(topic_end).find(piece) != std::string::npos;
}

void check_boiler(const BrokerRig& rig, bool is_there) {
    CHECK(tells(rig, kState, is_there ? "\"OTConnState\":true" : "\"OTConnState\":false"));
    CHECK(tells(rig, kState, is_there ? "\"OTConnLoss\":false" : "\"OTConnLoss\":true"));
    CHECK(tells(rig, kAvailability, is_there ? "\"ot\":\"online\"" : "\"ot\":\"offline\""));
    for (const std::string key : {"CHTemperature", "FlameLevel", "FlameState", "DHWTemperature", "FaultState"}) {
        CAPTURE(key);
        CHECK(tells(rig, kState, "\"" + key + "\":"));
        CHECK(tells(rig, kState, "\"" + key + "\":null") != is_there);
    }
}

}  // namespace

TEST_CASE("a boiler that falls silent is lost after 60 s: no old values any more; its next answer brings them back") {
    BrokerRig::run({}, 200'000, [](BrokerRig& rig) {
        rig.work_for(20'000);
        check_boiler(rig, true);
        rig.is_boiler_silent = true;
        rig.work_for(59'000);
        check_boiler(rig, true);
        rig.work_for(2'000 + kStatePeriodMs);
        check_boiler(rig, false);
        rig.work_for(30'000);
        check_boiler(rig, false);
        rig.is_boiler_silent = false;
        rig.work_for(3'000 + kStatePeriodMs);
        check_boiler(rig, true);
    });
}

TEST_CASE("a pushed room temperature counts for 960 s, then the broker gets no value and an error until the next one") {
    BrokerRig::run({}, 1'200'000, [](BrokerRig& rig) {
        rig.unit.values.set<Id::TempSource>(1);
        const auto check_room = [&](bool is_there) {
            CHECK(tells(rig, kState, is_there ? "\"temperature\":20.5" : "\"temperature\":null"));
            CHECK(tells(rig, kState, is_there ? "\"SensorError\":false" : "\"SensorError\":true"));
            CHECK(tells(rig, kState, "\"mqttSenState\":true"));
            CHECK(tells(rig, kState, is_there ? "\"mqttSenConnState\":true" : "\"mqttSenConnState\":null"));
            CHECK(tells(rig, kState, is_there ? "\"mqttSenTemp\":20.5" : "\"mqttSenTemp\":null"));
            CHECK(tells(rig, kState, "\"mqttSenLastSeen\":null") != is_there);
            CHECK(tells(rig, kAvailability, is_there ? "\"mqttSensor\":\"online\"" : "\"mqttSensor\":\"offline\""));
        };
        const auto push = [&] {
            CHECK(rig.unit.room.sensors().pushed_room().push(now_ms(), 20.5F) == PushResult::Taken);
        };
        rig.work_for(10'000);
        push();
        rig.work_for(10'000);
        check_room(true);
        rig.work_for(948'000);
        check_room(true);
        rig.work_for(3'000 + kStatePeriodMs);
        check_room(false);
        push();
        rig.work_for(kStatePeriodMs + 1'000);
        check_room(true);
    });
}

TEST_CASE("a pushed outside temperature is unknown after 960 s; only the heating curve goes on with the last one") {
    BrokerRig::run({{"OutTempSrc", std::uint8_t{2}}, {"HeatingAlgo", std::uint8_t{1}}}, 1'200'000, [](BrokerRig& rig) {
        rig.work_for(10'000);
        CHECK(rig.unit.room.sensors().pushed_outside().push(now_ms(), -4.5F) == PushResult::Taken);
        rig.work_for(958'000);
        CHECK(tells(rig, kState, "\"mqttOutSenConnState\":true"));
        CHECK(tells(rig, kState, "\"mqttOutSenTemp\":-4.5"));
        CHECK(tells(rig, kState, "\"OutsideTemp\":-4.5"));
        CHECK(tells(rig, kAvailability, "\"mqttOutSensor\":\"online\""));
        rig.work_for(3'000 + kStatePeriodMs);
        CHECK(tells(rig, kState, "\"mqttOutSenConnState\":null"));
        CHECK(tells(rig, kState, "\"mqttOutSenTemp\":null"));
        CHECK(tells(rig, kAvailability, "\"mqttOutSensor\":\"offline\""));
        CHECK(tells(rig, kState, "\"OutsideTemp\":null"));
        CHECK(tells(rig, kState, "\"curveOutsideState\":\"last\""));
        CHECK(rig.unit.room.sensors().orders().curve_outside.origin == Origin::Last);
        CHECK(rig.unit.room.sensors().orders().curve_outside.value_c == -4.5F);
    });
}

TEST_CASE("F02: a boiler with the other number format: 256 times too much as in the original, right with the switch") {
    BrokerRig::run({}, 600'000, [](BrokerRig& rig) {
        rig.exhaust_data = 0x3700;  // 55 degrees
        rig.work_for(100'000);
        CHECK(tells(rig, kState, "\"ExhaustTemp\":14080"));
        rig.unit.values.set<Id::ExhaustOther>(true);
        rig.work_for(kStatePeriodMs + 1'000);
        CHECK(tells(rig, kState, "\"ExhaustTemp\":null"));
        rig.work_for(200'000);  // two more answers
        CHECK(tells(rig, kState, "\"ExhaustTemp\":55"));
        rig.is_boiler_silent = true;
        rig.work_for(62'000 + kStatePeriodMs);
        CHECK(tells(rig, kState, "\"ExhaustTemp\":null"));
        rig.unit.values.set<Id::ExhaustOther>(false);
        rig.is_boiler_silent = false;
        rig.work_for(3'000 + kStatePeriodMs);
        CHECK(tells(rig, kState, "\"ExhaustTemp\":14080"));
    });
}
