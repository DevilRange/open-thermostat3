#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "ot3/sensors_ble_thermometer.h"

/// What the unit tests of the Bluetooth thermometer share.
namespace ot3::sensors::test {

inline constexpr BleAddress kAddress = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x03}};
inline constexpr std::string_view kConfigured = "a4:c1:38:01:02:03";
inline constexpr std::array<std::uint8_t, 5> kValue = {0xD0, 0x07, 0x2D, 0xB8, 0x0B};  // 20 degrees, 45 %, 3000 mV

inline constexpr SensorDeviations kOriginal = {
    .failure_lasts_until_value = false,
    .silence_from_start_fails = false,
    .unplanned_read_is_due = false,
    .repeating_thermometer_fails = false,
    .empty_value_is_none = false,
    .ble_range_checked = false,
    .reads_bthome = false,
};

/// 21 degrees, 50 %, 3000 mV, 100 %.
inline std::vector<std::uint8_t> custom_packet(std::uint8_t counter) {
    return {0x12, 0x16, 0x1A, 0x18, 0x03, 0x02, 0x01, 0x38,    0xC1, 0xA4,
            0x34, 0x08, 0x88, 0x13, 0xB8, 0x0B, 0x64, counter, 0x00};
}

/// A field with service data of BTHome v2 without encryption and these objects.
inline std::vector<std::uint8_t> bthome_packet(const std::vector<std::uint8_t>& objects) {
    const std::array<std::uint8_t, 5> head = {static_cast<std::uint8_t>(objects.size() + 4), 0x16, 0xD2, 0xFC, 0x40};
    std::vector<std::uint8_t> data(head.size() + objects.size());
    std::ranges::copy(objects, std::ranges::copy(head, data.begin()).out);
    return data;
}

/// 19 degrees, 40 %, 90 %, as pvvx sends it.
inline std::vector<std::uint8_t> bthome_values(std::uint8_t counter) {
    return bthome_packet({0x00, counter, 0x01, 0x5A, 0x02, 0x6C, 0x07, 0x03, 0xA0, 0x0F});
}

inline std::vector<std::uint8_t> stock_packet() {
    constexpr std::array<std::uint8_t, 7> kHead = {0x02, 0x01, 0x06, 0x11, 0x16, 0x95, 0xFE};
    std::vector<std::uint8_t> data(21, 0x50);
    std::ranges::copy(kHead, data.begin());
    return data;
}

/// A thermometer with its address, chosen as the source at this time.
inline BleThermometer chosen(std::uint32_t now_ms, const SensorDeviations& deviations = {}) {
    BleThermometer thermometer(deviations);
    CHECK(thermometer.set_address(now_ms, kConfigured));
    thermometer.set_enabled(now_ms, true);
    return thermometer;
}

inline bool send(BleThermometer& thermometer, std::uint32_t now_ms, const std::vector<std::uint8_t>& data) {
    return thermometer.receive(now_ms, {.sender = kAddress, .rssi_dbm = -61, .data = data});
}

/// A whole read that gives a value.
inline void read_value(BleThermometer& thermometer, std::uint32_t now_ms) {
    CHECK(thermometer.read_is_due(now_ms));
    thermometer.start_read(now_ms);
    CHECK(thermometer.read_finished(now_ms, kValue, -70));
}

}  // namespace ot3::sensors::test
