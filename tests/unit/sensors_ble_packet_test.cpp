// Packets of Bluetooth thermometers: which are taken, and what they say.
#include "ot3/sensors_ble_packet.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <initializer_list>
#include <vector>

namespace ot3::sensors {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr BleAddress kThermometer = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x0F}};

// 21.37 degrees, 45.67 %, 2987 mV, 88 %, counter 7.
const Bytes kCustomField = {0x12, 0x16, 0x1A, 0x18, 0x03, 0x02, 0x01, 0x38, 0xC1, 0xA4,
                            0x59, 0x08, 0xD7, 0x11, 0xAB, 0x0B, 0x58, 0x07, 0x00};

Bytes operator+(const Bytes& left, const Bytes& right) {
    Bytes both(left.size() + right.size());
    std::ranges::copy(right, std::ranges::copy(left, both.begin()).out);
    return both;
}

/// Service data with this UUID and so many bytes after it.
Bytes service_data(std::uint16_t uuid, std::size_t size) {
    Bytes field(4 + size, 0x55);
    field[0] = static_cast<std::uint8_t>(size + 3);
    field[1] = 0x16;
    field[2] = static_cast<std::uint8_t>(uuid & 0xFF);
    field[3] = static_cast<std::uint8_t>(uuid >> 8);
    return field;
}

ThermometerPacket read(const Bytes& data) {
    return read_packet({.sender = kThermometer, .rssi_dbm = -60, .data = data});
}

PacketKind kind_of(const Bytes& data) {
    return read(data).kind;
}

TEST_CASE("BLE address: text and comparison") {
    const BleAddressText text = to_text(kThermometer);
    CHECK(std::string_view(text.data(), text.size()) == "a4:c1:38:01:02:0f");
    CHECK(is_configured(kThermometer, "a4:c1:38:01:02:0f"));
    CHECK_FALSE(is_configured(kThermometer, "a4:c1:38:01:02:0e"));
    CHECK_FALSE(is_configured(kThermometer, "A4:C1:38:01:02:0F"));
    CHECK_FALSE(is_configured(kThermometer, "a4:c1:38:01:02:0f "));
    CHECK_FALSE(is_configured(kThermometer, "a4:c1:38"));
    CHECK_FALSE(is_configured(kThermometer, ""));
}

TEST_CASE("BLE packet: custom format") {
    const ThermometerPacket packet = read(kCustomField);
    CHECK(packet.kind == PacketKind::Custom);
    CHECK(packet.values.temperature_c == 21.37F);
    CHECK(packet.values.humidity_percent == 45);
    CHECK(packet.values.battery_mv == 2987);
    CHECK(packet.values.battery_percent == 88);
    CHECK(packet.counter == 7);
}

TEST_CASE("BLE packet: each byte of the prefix counts") {
    for (std::size_t i = 0; i < 6; ++i) {
        BleAddress other = kThermometer;
        other.bytes.at(i) ^= 0x01;
        const bool is_prefix = i < 3;
        const ThermometerPacket packet = read_packet({.sender = other, .data = kCustomField});
        CHECK((packet.kind == PacketKind::Ignored) == is_prefix);
    }
}

TEST_CASE("BLE packet: other fields before and after") {
    const Bytes flags = {0x02, 0x01, 0x06};
    const Bytes type_only = {0x01, 0xFF};
    CHECK(kind_of(flags + kCustomField) == PacketKind::Custom);
    CHECK(kind_of(type_only + kCustomField) == PacketKind::Custom);
    CHECK(kind_of(kCustomField + Bytes{0x00, 0x00}) == PacketKind::Custom);
    CHECK(kind_of(kCustomField + Bytes{0xFF}) == PacketKind::Custom);
}

TEST_CASE("BLE packet: only the first service data counts") {
    CHECK(kind_of(service_data(0x180F, 1) + kCustomField) == PacketKind::Ignored);
    CHECK(kind_of(service_data(0x181A, 0) + kCustomField) == PacketKind::Ignored);
    // Too short for a UUID: not service data at all.
    CHECK(kind_of(Bytes{0x02, 0x16, 0x1A} + kCustomField) == PacketKind::Custom);
    CHECK(kind_of(Bytes{0x01, 0x16} + kCustomField) == PacketKind::Custom);
}

TEST_CASE("BLE packet: broken lengths") {
    CHECK(kind_of({}) == PacketKind::Ignored);
    CHECK(kind_of(Bytes{0x00} + kCustomField) == PacketKind::Ignored);
    for (std::size_t size = 0; size < kCustomField.size(); ++size) {
        CHECK(kind_of(Bytes(kCustomField.begin(), kCustomField.begin() + static_cast<std::ptrdiff_t>(size))) ==
              PacketKind::Ignored);
    }
    for (int length = 0; length <= 0xFF; ++length) {
        Bytes data = kCustomField;
        data.front() = static_cast<std::uint8_t>(length);
        CHECK((kind_of(data) == PacketKind::Custom) == (length == 0x12));
    }
}

TEST_CASE("BLE packet: only 15 bytes with this UUID are the custom format") {
    for (std::size_t size = 0; size < 30; ++size) {
        CHECK((kind_of(service_data(0x181A, size)) == PacketKind::Custom) == (size == 15));
        CHECK(kind_of(service_data(0x181B, size)) == PacketKind::Ignored);
        CHECK(kind_of(service_data(0xFCD2, size)) == PacketKind::Ignored);
    }
}

TEST_CASE("BLE packet: the two sizes of the stock firmware") {
    for (std::size_t size = 0; size < 24; ++size) {
        for (std::size_t filler = 0; filler < 24; ++filler) {
            Bytes data = service_data(0xFE95, size);
            data.resize(data.size() + filler, 0x00);
            const bool is_known = (data.size() == 21 && size == 14) || (data.size() == 31 && size == 12);
            CHECK((kind_of(data) == PacketKind::Stock) == is_known);
        }
    }
    const ThermometerPacket packet = read(Bytes{0x02, 0x01, 0x06} + service_data(0xFE95, 14));
    CHECK(packet.kind == PacketKind::Stock);
    CHECK(packet.values.temperature_c == 0.0F);
    CHECK(packet.values.battery_mv == 0);
    CHECK(packet.counter == 0);
}

TEST_CASE("BLE address from the settings: 17 characters or none") {
    constexpr BleAddressText kNone{};
    CHECK(usable_address("A4:C1:38:01:02:03") ==
          BleAddressText{'A', '4', ':', 'C', '1', ':', '3', '8', ':', '0', '1', ':', '0', '2', ':', '0', '3'});
    for (const std::string_view odd : {"", "null", "a4:c1:38:01:02:0", "a4:c1:38:01:02:03 "}) {
        CHECK(usable_address(odd) == kNone);
    }
}

TEST_CASE("BLE packet: impossible values are not refused") {
    Bytes data = kCustomField;
    std::fill(data.begin() + 10, data.end(), std::uint8_t{0xFF});
    const ThermometerPacket packet = read(data);
    CHECK(packet.kind == PacketKind::Custom);
    CHECK(packet.values.temperature_c == -0.01F);
    CHECK(packet.values.humidity_percent == 143);  // 655 % in 8 bits
    CHECK(packet.values.battery_mv == 65'535);
    CHECK(packet.values.battery_percent == 255);
}

}  // namespace
}  // namespace ot3::sensors
