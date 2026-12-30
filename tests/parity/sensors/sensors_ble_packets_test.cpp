// Vectors of specs/vectors/05-ble.json, broadcast packets: "single_packets" and "sequences".
#include <doctest/doctest.h>

#include "ot3/sensors_ble_scan_list.h"
#include "ot3/sensors_ble_thermometer.h"
#include "sensors_vectors.h"

namespace ot3::test {
namespace {

constexpr std::uint32_t kPacketMs = 5000;  // "last_seen_ms" of every accepted single packet

/// 1 comparison, and 7 for every device in the list.
void compare_scan_list(Comparison& comparison, const json::Value& expected, const sensors::ScanList& list) {
    REQUIRE(expected.size() == list.devices().size());
    comparison.same("devices", expected.size(), list.devices().size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const json::Value& device = expected[i];
        const sensors::FoundThermometer& found = list.devices()[i];
        comparison.same("address", true, address_of(device["address"].text()) == found.address);
        comparison.same("temperature", single_or_nan(device["temperature"]), found.values.temperature_c);
        comparison.same("humidity", device["humidity"].integer<int>(), found.values.humidity_percent);
        comparison.same("battery_mv", device["battery_mv"].integer<int>(), found.values.battery_mv);
        comparison.same("battery_level", device["battery_level"].integer<int>(), found.values.battery_percent);
        comparison.same("rssi", device["rssi"].integer<int>(), found.rssi_dbm);
        comparison.same("connectable", flag_of(device["connectable"]), found.is_connectable);
    }
}

TEST_CASE("05-ble single_packets") {
    const json::Value vectors = load_vectors("05-ble.json");
    const json::Value& packets = vectors["single_packets"];
    REQUIRE(packets.size() == 78);
    Comparison comparison;
    std::size_t scans = 0;
    for (const json::Value& packet : packets.items()) {
        CAPTURE(packet["name"].text());
        const json::Value& configured =
            packet.has("configured_address") ? packet["configured_address"] : vectors["configured_address"];
        const std::vector<std::uint8_t> data = bytes_of(packet["data"].text());
        REQUIRE(data.size() == packet["length"].integer<std::size_t>());
        const sensors::Advertisement advertisement = {
            .sender = address_of(packet["address"].text()),
            .rssi_dbm = packet["rssi"].integer<std::int8_t>(),
            .data = data,
        };
        const bool is_scanning = flag_of(packet["scan_mode"]);
        sensors::BleThermometer thermometer = thermometer_at(configured.text(), kOriginalSensors);
        if (is_scanning) {
            thermometer.start_scan();
        }
        const bool accepted = thermometer.receive(kPacketMs, advertisement);
        comparison.same("accepted", flag_of(packet["accepted"]), accepted);
        compare_state(comparison, packet["after"], thermometer, kPacketMs);
        REQUIRE(is_scanning == packet.has("scan_list"));
        if (is_scanning) {
            ++scans;
            sensors::ScanList list(kOriginalSensors);
            list.add(advertisement);
            compare_scan_list(comparison, packet["scan_list"], list);
        }
    }
    REQUIRE(scans == 3);
    comparison.finish((78 * (1 + kComparisonsPerState)) + (3 * 8));
}

TEST_CASE("05-ble sequences") {
    constexpr std::int8_t kRssiDbm = -60;  // of every packet in the sequences
    const json::Value vectors = load_vectors("05-ble.json");
    REQUIRE(vectors["sequences"].size() == 19);
    const std::string& configured = vectors["configured_address"].text();
    Comparison comparison;
    std::size_t steps = 0;
    for (const json::Value& sequence : vectors["sequences"].items()) {
        CAPTURE(sequence["name"].text());
        sensors::BleThermometer thermometer = thermometer_at(configured, kOriginalSensors);
        for (const json::Value& step : sequence["steps"].items()) {
            const auto now_ms = step["at_ms"].integer<std::uint32_t>();
            CAPTURE(now_ms);
            if (step.has("data")) {
                const std::vector<std::uint8_t> data = bytes_of(step["data"].text());
                CHECK(thermometer.receive(now_ms,
                                          {.sender = address_of(configured), .rssi_dbm = kRssiDbm, .data = data}));
            }
            thermometer.update(now_ms);
            ++steps;
            comparison.same("fresh", flag_of(step["fresh"]), thermometer.is_good(now_ms));
            compare_state(comparison, step["after"], thermometer, now_ms);
        }
    }
    CHECK(steps == 89);
    comparison.finish(steps * (1 + kComparisonsPerState));
}

}  // namespace
}  // namespace ot3::test
