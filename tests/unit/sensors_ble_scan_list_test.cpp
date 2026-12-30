// The list of thermometers found by a search.
#include "ot3/sensors_ble_scan_list.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <vector>

namespace ot3::sensors {
namespace {

BleAddress device(std::uint8_t number) {
    return {{0xA4, 0xC1, 0x38, 0x00, 0x00, number}};
}

/// 21 degrees with this battery charge.
std::vector<std::uint8_t> custom_packet(std::uint8_t battery_percent) {
    return {
        0x12, 0x16, 0x1A, 0x18, 0x03, 0x02, 0x01, 0x38, 0xC1, 0xA4, 0x34, 0x08, 0x88, 0x13, 0xB8, 0x0B, battery_percent,
        0x01, 0x00};
}

TEST_CASE("BLE scan list: usable packets only, both kinds") {
    ScanList list;
    CHECK(list.devices().empty());
    const std::vector<std::uint8_t> flags = {0x02, 0x01, 0x06};
    list.add({.sender = device(1), .data = flags});
    CHECK(list.devices().empty());

    const std::vector<std::uint8_t> custom = custom_packet(77);
    list.add({.sender = device(1), .rssi_dbm = -50, .data = custom});
    std::vector<std::uint8_t> stock(21);
    std::ranges::copy(std::array{0x02, 0x01, 0x06, 0x11, 0x16, 0x95, 0xFE}, stock.begin());
    list.add({.sender = device(2), .rssi_dbm = -80, .data = stock});
    REQUIRE(list.devices().size() == 2);
    CHECK(list.devices()[0].address == device(1));
    CHECK(list.devices()[0].values.battery_percent == 77);
    CHECK(list.devices()[0].rssi_dbm == -50);
    CHECK_FALSE(list.devices()[0].is_connectable);
    CHECK(list.devices()[1].address == device(2));
    CHECK(list.devices()[1].rssi_dbm == -80);
    CHECK(list.devices()[1].is_connectable);

    list.clear();
    CHECK(list.devices().empty());
}

TEST_CASE("BLE scan list: a device keeps its first entry, also when the list is full; the 11th is left out") {
    ScanList list;
    const std::vector<std::uint8_t> first = custom_packet(50);
    const std::vector<std::uint8_t> later = custom_packet(49);
    for (std::uint8_t number = 0; number < 12; ++number) {
        list.add({.sender = device(number), .rssi_dbm = -50, .data = first});
        list.add({.sender = device(number), .rssi_dbm = -60, .data = later});
        list.add({.sender = device(0), .rssi_dbm = -70, .data = later});
        CHECK(list.devices().size() == (number < 10 ? number + 1U : 10U));
    }
    CHECK(list.devices()[9].address == device(9));
    for (const FoundThermometer& found : list.devices()) {
        CHECK(found.values.battery_percent == 50);
        CHECK(found.rssi_dbm == -50);
    }
}

}  // namespace
}  // namespace ot3::sensors
