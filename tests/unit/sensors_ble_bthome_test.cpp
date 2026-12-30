// Thermometers that send BTHome v2 (B163): reading, and never two formats of one thermometer mixed.
#include "ot3/sensors_ble_bthome.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

#include "ot3/sensors_ble_scan_list.h"
#include "sensors_ble_bench.h"

namespace ot3::sensors {
namespace {

using namespace test;
using Bytes = std::vector<std::uint8_t>;

ThermometerPacket read(const Bytes& data, const SensorDeviations& deviations = {}) {
    return read_packet({.sender = kAddress, .rssi_dbm = -60, .data = data}, deviations);
}

/// The values of these objects. The packet has to be a good one.
ThermometerValues values_of(const Bytes& objects) {
    const ThermometerPacket packet = read(bthome_packet(objects));
    CHECK(packet.kind == PacketKind::BtHome);
    return packet.values;
}

bool is_ignored(const Bytes& objects) {
    return read(bthome_packet(objects)).kind == PacketKind::Ignored;
}

TEST_CASE("BTHome: published examples") {
    // docs/research/ble-thermometers.md, 6.1
    const ThermometerPacket documented = read({0x0A, 0x16, 0xD2, 0xFC, 0x40, 0x02, 0xC4, 0x09, 0x03, 0xBF, 0x13});
    CHECK(documented.kind == PacketKind::BtHome);
    CHECK(documented.values.temperature_c == 25.0F);
    CHECK(documented.values.humidity_percent == 50);
    CHECK(documented.humidity_raw == 5055);
    const ThermometerPacket pvvx =
        read({0x0E, 0x16, 0xD2, 0xFC, 0x40, 0x00, 0xD6, 0x01, 0x50, 0x02, 0x80, 0x07, 0x03, 0x8A, 0x13});
    CHECK(pvvx.values.temperature_c == 19.2F);
    CHECK(pvvx.values.humidity_percent == 50);
    CHECK(pvvx.values.battery_percent == 80);
    CHECK(pvvx.values.battery_mv == 0);
    CHECK(pvvx.counter == 214);
    const Bytes voltage = {0x0B, 0x16, 0xD2, 0xFC, 0x40, 0x00, 0xD9, 0x0C, 0xD1, 0x0A, 0x10, 0x00};
    CHECK(read(voltage).kind == PacketKind::Ignored);  // no temperature
}

TEST_CASE("BTHome: ignored if switched off, encrypted, of another version, or from another maker") {
    const Bytes good = bthome_values(1);
    CHECK(read(good).kind == PacketKind::BtHome);
    CHECK(read(good, kOriginal).kind == PacketKind::Ignored);
    for (unsigned info = 0; info < 256; ++info) {
        Bytes data = good;
        data[4] = static_cast<std::uint8_t>(info);
        const bool is_plain_version_2 = info >> 5 == 2 && info % 2 == 0;
        CHECK((read(data).kind == PacketKind::BtHome) == is_plain_version_2);
    }
    const BleAddress other = {{0xA4, 0xC1, 0x39, 0x01, 0x02, 0x03}};
    CHECK(read_packet({.sender = other, .data = good}).kind == PacketKind::Ignored);
    CHECK(read({0x03, 0x16, 0xD2, 0xFC}).kind == PacketKind::Ignored);
    CHECK(read({0x04, 0x16, 0xD2, 0xFC, 0x40}).kind == PacketKind::Ignored);
}

TEST_CASE("BTHome: both resolutions of temperature and humidity, below zero, voltage") {
    CHECK(values_of({0x02, 0xFF, 0xFF}).temperature_c == -0.01F);
    CHECK(values_of({0x45, 0x11, 0x01}).temperature_c == 27.3F);
    CHECK(values_of({0x45, 0xF6, 0xFF}).temperature_c == -1.0F);
    CHECK(values_of({0x02, 0xD0, 0x07, 0x2E, 0x23}).humidity_percent == 35);
    CHECK(values_of({0x02, 0xD0, 0x07, 0x03, 0xFF, 0x11}).humidity_percent == 46);  // cut, not rounded, as custom
    CHECK(values_of({0x02, 0xD0, 0x07, 0x0C, 0xD1, 0x0A}).battery_mv == 2769);
    CHECK(values_of({0x02, 0xD0, 0x07, 0x02, 0x00, 0x00, 0x45, 0x00, 0x00}).temperature_c == 20.0F);  // the first
}

TEST_CASE("BTHome: a battery value that is not told is no 0; the custom format and a read tell both") {
    struct Row {
        Bytes objects;
        bool tells_mv;
        bool tells_percent;
    };
    const Row rows[] = {
        {.objects = {0x02, 0xD0, 0x07}, .tells_mv = false, .tells_percent = false},
        {.objects = {0x01, 0x00, 0x02, 0xD0, 0x07}, .tells_mv = false, .tells_percent = true},  // really 0 %
        {.objects = {0x02, 0xD0, 0x07, 0x0C, 0xD1, 0x0A}, .tells_mv = true, .tells_percent = false},
        {.objects = {0x01, 0x50, 0x02, 0xD0, 0x07, 0x0C, 0x00, 0x00}, .tells_mv = true, .tells_percent = true},
    };
    for (const Row& row : rows) {
        CAPTURE(row.objects.size());
        const ThermometerValues values = values_of(row.objects);
        CHECK(values.tells_battery_mv == row.tells_mv);
        CHECK(values.tells_battery_percent == row.tells_percent);
        BleThermometer thermometer = chosen(1000);
        REQUIRE(send(thermometer, 2000, bthome_packet(row.objects)));
        CHECK(thermometer.values().tells_battery_mv == row.tells_mv);
        CHECK(thermometer.values().tells_battery_percent == row.tells_percent);
        REQUIRE(send(thermometer, 2000 + 600'000, custom_packet(1)));
        CHECK(thermometer.values().tells_battery_mv);
        CHECK(thermometer.values().tells_battery_percent);
    }
    const std::optional<ThermometerValues> read_over_connection = decode_connected_value(kValue);
    REQUIRE(read_over_connection.has_value());
    CHECK(read_over_connection->tells_battery_mv);
    CHECK(read_over_connection->tells_battery_percent);
}

TEST_CASE("BTHome: known objects are stepped over, an unknown one ends the reading, a cut one spoils the packet") {
    // pressure, power, count, energy, text of variable length
    CHECK(values_of({0x04, 0x13, 0x8A, 0x01, 0x0B, 1, 2, 3, 0x3D, 1, 2, 0x3E, 1, 2, 3, 4, 0x45, 0xC8, 0x00})
              .temperature_c == 20.0F);
    const ThermometerValues before = values_of({0x02, 0xD0, 0x07, 0x30, 0x03, 0x88, 0x13});
    CHECK(before.temperature_c == 20.0F);
    CHECK(before.humidity_percent == 0);
    CHECK(is_ignored({0x30, 0x02, 0xD0, 0x07}));
    CHECK(is_ignored({0xF0, 0x02, 0xD0, 0x07}));
    CHECK(is_ignored({0x02, 0xD0}));
    CHECK(is_ignored({0x02}));
    CHECK(is_ignored({0x02, 0xD0, 0x07, 0x03}));
    CHECK(is_ignored({0x02, 0xD0, 0x07, 0x03, 0x88}));
    CHECK(is_ignored({}));
}

TEST_CASE("BTHome: sizes of all objects up to the coarse temperature") {
    // https://bthome.io/format/, looked up on 2026-12-30
    const Bytes one = {0x00, 0x01, 0x09, 0x2E, 0x2F};
    const Bytes three = {0x04, 0x05, 0x0A, 0x0B, 0x42};
    for (unsigned object = 0; object < 0x45; ++object) {
        if (object == 0x02) {
            continue;
        }
        const auto is_in = [object](const Bytes& list) { return std::ranges::count(list, object) != 0; };
        const bool is_binary = (object >= 0x0F && object <= 0x2D && (object < 0x12 || object > 0x14));
        const bool is_unknown = (object >= 0x30 && object <= 0x3B && object != 0x3A);
        const std::size_t size = is_unknown                                  ? 0
                                 : is_binary || is_in(one) || object == 0x3A ? 1
                                 : is_in(three)                              ? 3
                                 : object == 0x3E                            ? 4
                                                                             : 2;
        CAPTURE(object);
        Bytes objects(1 + size + 3, 0x02);
        objects.front() = static_cast<std::uint8_t>(object);
        std::ranges::copy(Bytes{0x45, 0xC8, 0x00}, objects.end() - 3);
        CHECK(is_ignored(objects) == is_unknown);
        if (!is_unknown) {
            CHECK(values_of(objects).temperature_c == 20.0F);
        }
    }
}

TEST_CASE("B163: a thermometer with BTHome is a source like any other") {
    BleThermometer thermometer = chosen(1000);
    for (std::uint8_t counter = 1; counter <= 10; ++counter) {
        const std::uint32_t now_ms = 1000U + (counter * 10'000U);
        CHECK(send(thermometer, now_ms, bthome_values(counter)));
        CHECK_FALSE(send(thermometer, now_ms + 2500, bthome_packet({0x00, counter, 0x0C, 0xC4, 0x0B, 0x10, 0x00})));
        CHECK(thermometer.age_ms(now_ms + 2500) == 2500);  // the voltage renews nothing
    }
    CHECK(thermometer.is_good(101'000));
    CHECK(thermometer.values().temperature_c == 19.0F);
    CHECK(thermometer.statistics().received() == 10);
    CHECK(thermometer.statistics().lost() == 0);
    CHECK(send(thermometer, 131'000, bthome_values(13)));
    CHECK(thermometer.statistics().lost() == 2);
    CHECK_FALSE(thermometer.is_good(131'000 + 90'001));

    BleThermometer original = chosen(1000, kOriginal);
    CHECK_FALSE(send(original, 2000, bthome_values(1)));
    CHECK_FALSE(original.is_ready());
}

TEST_CASE("B163: custom is always taken, BTHome only without a young custom value") {
    BleThermometer thermometer = chosen(1000);
    CHECK(send(thermometer, 2000, custom_packet(200)));
    CHECK_FALSE(send(thermometer, 3000, bthome_values(5)));
    CHECK(thermometer.values().temperature_c == 21.0F);
    CHECK_FALSE(send(thermometer, 2000 + 180'000, bthome_values(6)));  // exactly at the limit it still counts
    CHECK(send(thermometer, 2000 + 180'001, bthome_values(7)));
    CHECK(thermometer.is_good(182'001));
    CHECK(thermometer.values().temperature_c == 19.0F);
    CHECK(thermometer.statistics().received() == 2);
    CHECK(thermometer.statistics().lost() == 0);  // the counters have nothing to do with each other
    CHECK(thermometer.statistics().average_interval_ms() == 60'000);
    CHECK(send(thermometer, 190'000, bthome_values(8)));
    CHECK(send(thermometer, 191'000, custom_packet(30)));
    CHECK(thermometer.values().temperature_c == 21.0F);
    CHECK(thermometer.statistics().lost() == 0);
    CHECK_FALSE(send(thermometer, 192'000, bthome_values(9)));
}

TEST_CASE("B163: both formats in turn for a day, only custom counts") {
    BleThermometer thermometer = chosen(1000);
    CHECK(send(thermometer, 1000, bthome_values(0)));  // the first one that comes
    for (std::uint32_t i = 1; i < 8640; ++i) {
        const auto counter = static_cast<std::uint8_t>(i);
        const std::uint32_t now_ms = 1000 + (i * 10'000);
        thermometer.update(now_ms);
        CHECK(send(thermometer, now_ms, custom_packet(counter)));
        CHECK_FALSE(send(thermometer, now_ms + 2500, bthome_values(counter)));
        REQUIRE(thermometer.values().temperature_c == 21.0F);
    }
    CHECK(thermometer.statistics().lost() == 0);
    CHECK_FALSE(thermometer.repeats_itself());
}

TEST_CASE("B163: BTHome after a read over a connection waits for its age limit, too") {
    BleThermometer thermometer = chosen(1000);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    read_value(thermometer, 2000);
    CHECK_FALSE(send(thermometer, 2000 + 240'000, bthome_values(1)));
    CHECK(send(thermometer, 2000 + 240'001, bthome_values(1)));
}

TEST_CASE("B163: a new address or a new choice begins without a format") {
    BleThermometer thermometer = chosen(1000);
    CHECK(send(thermometer, 1000, custom_packet(1)));
    thermometer.set_enabled(2000, false);
    thermometer.set_enabled(3000, true);
    CHECK(send(thermometer, 3000, bthome_values(1)));
}

TEST_CASE("B163: scan list with BTHome, and a place for the chosen thermometer") {
    const Bytes bthome = bthome_values(1);
    const Bytes custom = custom_packet(1);
    const auto fill = [&bthome](ScanList& list) {
        for (std::uint8_t number = 10; number < 22; ++number) {
            list.add({.sender = {{0xA4, 0xC1, 0x38, 0, 0, number}}, .rssi_dbm = -50, .data = bthome});
        }
    };
    ScanList list;
    list.clear(kConfigured);
    fill(list);
    REQUIRE(list.devices().size() == ScanList::kMost);
    CHECK(list.devices()[9].values.temperature_c == 19.0F);
    CHECK_FALSE(list.devices()[9].is_connectable);
    list.add({.sender = kAddress, .rssi_dbm = -60, .data = custom});
    list.add({.sender = kAddress, .rssi_dbm = -70, .data = custom});
    REQUIRE(list.devices().size() == ScanList::kMost);
    CHECK(list.devices()[9].address == kAddress);
    CHECK(list.devices()[9].rssi_dbm == -60);
    CHECK(list.devices()[8].address.bytes[5] == 18);
    list.clear();
    fill(list);
    list.add({.sender = kAddress, .data = custom});
    CHECK(list.devices()[9].address.bytes[5] == 19);

    ScanList original(kOriginal);
    original.clear(kConfigured);
    fill(original);
    CHECK(original.devices().empty());
    for (std::uint8_t number = 10; number < 20; ++number) {
        original.add({.sender = {{0xA4, 0xC1, 0x38, 0, 0, number}}, .data = custom});
    }
    original.add({.sender = kAddress, .data = custom});
    CHECK(original.devices()[9].address.bytes[5] == 19);
}

}  // namespace
}  // namespace ot3::sensors
