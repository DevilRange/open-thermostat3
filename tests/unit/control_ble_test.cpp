// The Bluetooth thermometer together with the control: no address (B132, B67), and another address while the old
// thermometer is still good. Rules: spec 01, 8.4, and B118.
#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>
#include <vector>

#include "control_ble_rig.h"
#include "ot3/fallback_limits.h"

namespace {

using namespace ot3::control;
using namespace ot3::control::test;
using ot3::sensors::test::kValue;
using ot3::sensors::test::stock_packet;

constexpr std::string_view kNone;
constexpr std::string_view kOther = "a4:c1:38:01:02:04";
constexpr BleAddress kOtherAddress = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x04}};
constexpr int kWaitS = 180;

/// The room value stays as it is for 180 s after this change, then it counts no longer. The next step is the change.
void check_old_value_ends(BleRig& rig, float old_c) {
    rig.step();
    CHECK_FALSE(rig.room().ready);
    for (int second = 0; second < kWaitS; ++second) {
        rig.send(kAddress, 2500);  // the thermometer of before still sends
        rig.step();
        REQUIRE_FALSE(rig.room().failed);
        REQUIRE(rig.room().raw_c == old_c);
    }
    rig.send(kAddress, 2500);
    rig.step();
    CHECK(rig.room().failed);
    CHECK(rig.room().raw_c == old_c);
    rig.steps(10);
    CHECK(rig.heats_without_sensor());
}

TEST_CASE("BLE and control: no address from the start is a failed sensor after 180 s") {
    for (const bool heats : {true, false}) {
        CAPTURE(heats);
        BleRig rig(RoomSource::Ble, kNone);
        rig.settings.heating.heat_on_sensor_failure = heats;
        rig.steps(1 + kWaitS);
        CHECK_FALSE(rig.room().failed);
        CHECK_FALSE(rig.requests().heating);  // no value yet: it waits
        rig.step();
        CHECK(rig.room().failed);
        rig.steps(10);
        CHECK(rig.heats_without_sensor() == heats);
        CHECK(rig.requests().heating == heats);
        CHECK_FALSE(rig.room().valid);
    }
}

TEST_CASE("BLE and control: Bluetooth without an address chosen while heating, the old value ends after 180 s") {
    BleRig rig(RoomSource::Pushed, kNone);
    rig.heat_with_20();
    rig.choose(RoomSource::Ble, kNone);
    check_old_value_ends(rig, 20.0F);
    for (int i = 0; i < 12; ++i) {  // for good, also across the wrap of the counter
        rig.step(5 * 24 * fallback::kHourMs);
        CHECK(rig.heats_without_sensor());
    }
    rig.settings.heating.heat_on_sensor_failure = false;
    rig.change_settings();
    rig.steps(10);
    CHECK_FALSE(rig.requests().heating);
}

TEST_CASE("BLE and control: without an address the built-in sensor stands in after 180 s if F01 is on") {
    for (const bool from_start : {true, false}) {
        CAPTURE(from_start);
        BleRig rig(from_start ? RoomSource::Ble : RoomSource::Pushed, kNone);
        rig.settings.sensors.fallback_to_builtin = true;
        if (!from_start) {
            rig.heat_with_20();
            rig.choose(RoomSource::Ble, kNone);
        }
        rig.steps(1 + kWaitS);
        CHECK_FALSE(rig.active());
        rig.step();
        CHECK(rig.active());
        CHECK_FALSE(rig.room().failed);
        CHECK(rig.room().raw_c == doctest::Approx(23.0).epsilon(0.0001));
    }
}

TEST_CASE("BLE and control: another address or none while the old thermometer is good, its value ends after 180 s") {
    for (const std::string_view next : {kOther, kNone}) {
        CAPTURE(next);
        BleRig rig(RoomSource::Ble, kConfigured);
        rig.heat_with_20();
        rig.choose(RoomSource::Ble, next);
        check_old_value_ends(rig, 20.0F);
        rig.choose(RoomSource::Ble, kConfigured);  // the first one again: a failure until it has sent something
        rig.steps(10);
        CHECK(rig.heats_without_sensor());
        rig.send(kAddress, 2300);
        rig.step();
        CHECK_FALSE(rig.room().failed);
        CHECK(rig.room().raw_c == 23.0F);
    }
}

TEST_CASE("BLE and control: the first value of the new address counts at once, one of the old address never") {
    BleRig rig(RoomSource::Ble, kConfigured);
    rig.heat_with_20();
    rig.choose(RoomSource::Ble, kOther);
    rig.steps(100);
    rig.send(kAddress, 2500);
    rig.step();
    CHECK_FALSE(rig.room().ready);
    CHECK(rig.room().raw_c == 20.0F);
    rig.send(kOtherAddress, 1900);
    rig.step();
    CHECK(rig.room().ready);
    CHECK(rig.room().raw_c == 19.0F);
    rig.steps(80);  // 182 s after the change; without another packet the usual limit follows, here 90 s
    CHECK_FALSE(rig.room().failed);
}

TEST_CASE("BLE and control: a read of the old address that ends after the change gives no value") {
    BleRig rig(RoomSource::Ble, kConfigured);
    rig.heat_with_20();
    const std::vector<std::uint8_t> packet = stock_packet();
    CHECK_FALSE(rig.thermometer.receive(rig.now_ms, {.sender = kAddress, .data = packet}));
    rig.send(kAddress, 2100);
    rig.step();
    rig.thermometer.start_read(rig.now_ms);
    rig.thermometer.read_step_done(rig.now_ms);
    rig.choose(RoomSource::Ble, kOther);
    rig.step();
    CHECK_FALSE(rig.thermometer.read_finished(rig.now_ms, kValue, -70));  // 20.0
    rig.steps(kWaitS);
    CHECK_FALSE(rig.room().ready);
    CHECK(rig.room().raw_c == 21.0F);
    rig.step();
    CHECK(rig.room().failed);
}

TEST_CASE("BLE and control: with F01 a new address ends the old value the same way, then the built-in sensor") {
    BleRig rig(RoomSource::Ble, kConfigured);
    rig.settings.sensors.fallback_to_builtin = true;
    rig.heat_with_20();
    rig.choose(RoomSource::Ble, kOther);
    rig.steps(1 + kWaitS);
    CHECK_FALSE(rig.active());
    CHECK(rig.room().raw_c == 20.0F);
    rig.step();
    CHECK(rig.active());
    CHECK_FALSE(rig.room().failed);
    CHECK(rig.room().raw_c == doctest::Approx(23.0).epsilon(0.0001));
}

}  // namespace
