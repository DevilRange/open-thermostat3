// The thermometers of tests/data/ble/thermometers.json: with every fix off we hold the same as the original, which was
// computed with its machine code. With the fixes on only the cases named here change.
#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "sensors_vectors.h"

namespace ot3::test {
namespace {

struct Packet {
    std::uint32_t at_ms = 0;
    sensors::BleAddress sender;
    std::vector<std::uint8_t> data;
};

/// All packets of a case in the order of their arrival. The coded PHY of "long-range" does not reach us.
std::vector<Packet> packets_of(const json::Value& played) {
    std::vector<Packet> packets;
    for (const json::Value& thermometer : played["thermometers"].items()) {
        if (thermometer["phy"].text() != "1M") {
            continue;
        }
        for (const json::Value& each : thermometer["advertising"].items()) {
            const auto count = each.has("count") ? each["count"].integer<std::uint32_t>() : 1U;
            const auto every_ms = each.has("every_ms") ? each["every_ms"].integer<std::uint32_t>() : 0U;
            for (std::uint32_t i = 0; i < count; ++i) {
                packets.push_back({.at_ms = each["from_ms"].integer<std::uint32_t>() + (i * every_ms),
                                   .sender = address_of(thermometer["address"].text()),
                                   .data = bytes_of(each["data"].text())});
            }
        }
    }
    std::ranges::stable_sort(packets, {}, &Packet::at_ms);
    return packets;
}

std::string state_of(const sensors::BleThermometer& thermometer, std::uint32_t now_ms) {
    if (!thermometer.is_ready()) {
        return "not ready";
    }
    return thermometer.is_good(now_ms) ? "good" : "failed";
}

json::Value played_cases() {
    return json::load(std::string(OT3_VECTOR_DIR) + "/../../tests/data/ble/thermometers.json")["cases"];
}

/// Plays a case. `at` is called at each time of "expected_original", after the packets up to then.
template <typename Function>
void play(const json::Value& played, sensors::BleThermometer& thermometer, Function at) {
    constexpr std::uint32_t kStartMs = 1000;  // the time 0 stands for "never" in the original
    const std::vector<Packet> packets = packets_of(played);
    auto next = packets.begin();
    for (const json::Value& expected : played["expected_original"].items()) {
        const auto at_ms = expected["at_ms"].integer<std::uint32_t>();
        for (; next != packets.end() && next->at_ms <= at_ms; ++next) {
            thermometer.update(kStartMs + next->at_ms);
            (void)thermometer.receive(kStartMs + next->at_ms, {.sender = next->sender, .data = next->data});
        }
        thermometer.update(kStartMs + at_ms);
        at(expected, kStartMs + at_ms);
    }
}

TEST_CASE("played thermometers: as the original with every fix off") {
    const json::Value cases = played_cases();
    REQUIRE(cases.size() == 24);
    Comparison comparison;
    std::size_t times = 0;
    std::size_t values = 0;
    for (const json::Value& played : cases.items()) {
        CAPTURE(played["id"].text());
        sensors::BleThermometer thermometer = thermometer_at(played["configured_address"].text(), kOriginalSensors);
        play(played, thermometer, [&](const json::Value& expected, std::uint32_t now_ms) {
            CAPTURE(now_ms);
            ++times;
            comparison.same("state", expected["state"].text(), state_of(thermometer, now_ms));
            if (expected.has("connected_mode")) {
                comparison.same("connected mode", flag_of(expected["connected_mode"]), thermometer.schedule().is_on());
            }
            if (expected.has("temperature")) {
                ++values;
                const sensors::ThermometerValues& held = thermometer.values();
                CHECK(held.temperature_c == doctest::Approx(expected["temperature"].number()).epsilon(0.00001));
                comparison.same("humidity", expected["humidity"].integer<int>(), int{held.humidity_percent});
                comparison.same("voltage", expected["battery_mv"].integer<int>(), int{held.battery_mv});
                comparison.same("battery", expected["battery_level"].integer<int>(), int{held.battery_percent});
                comparison.same("received", expected["received"].integer<std::uint32_t>(),
                                thermometer.statistics().received());
                comparison.same("lost", expected["lost"].integer<std::uint32_t>(), thermometer.statistics().lost());
            }
        });
    }
    comparison.finish(times + (5 * values) + 4);
    CHECK(times == 78);
    CHECK(values == 63);
}

TEST_CASE("played thermometers: what the fixes change") {
    // The states at the times of the list. All other cases stay as they are.
    const std::map<std::string, std::vector<std::string>> changed = {
        {"bthome-new", {"good", "good"}},
        {"zero-from-the-start", {"not ready", "not ready"}},
    };
    std::size_t found = 0;
    const json::Value cases = played_cases();
    for (const json::Value& played : cases.items()) {
        const std::string& id = played["id"].text();
        CAPTURE(id);
        sensors::BleThermometer thermometer = thermometer_at(played["configured_address"].text(), {});
        std::vector<std::string> states;
        std::vector<std::string> original;
        play(played, thermometer, [&](const json::Value& expected, std::uint32_t now_ms) {
            states.push_back(state_of(thermometer, now_ms));
            original.push_back(expected["state"].text());
        });
        const auto entry = changed.find(id);
        found += entry != changed.end() ? 1U : 0U;
        CHECK(states == (entry != changed.end() ? entry->second : original));
        if (id == "bthome-new") {
            CHECK(thermometer.values().temperature_c == 20.85F);
            CHECK(thermometer.statistics().received() == 4);
        }
        if (id == "damaged") {  // it has one packet with -45 degrees
            CHECK(thermometer.values().temperature_c == 21.51F);
            CHECK(thermometer.statistics().received() == 3);
            CHECK(thermometer.statistics().lost() == 1);
        }
    }
    CHECK(found == changed.size());
}

}  // namespace
}  // namespace ot3::test
