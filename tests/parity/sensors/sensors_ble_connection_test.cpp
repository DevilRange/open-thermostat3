// Vectors of specs/vectors/05-ble.json, reads over a connection: "connected_mode".
#include <doctest/doctest.h>

#include <array>

#include "ot3/sensors_ble_thermometer.h"
#include "sensors_vectors.h"

namespace ot3::test {
namespace {

constexpr std::uint32_t kReadMs = 5000;  // "last_seen_ms" of every accepted value

/// Steps that worked before the read ended.
int steps_done(const json::Value& failure) {
    constexpr std::array<std::string_view, 4> kSteps = {"connect", "service", "characteristic", "read"};
    if (failure.is_null()) {
        return static_cast<int>(kSteps.size()) - 1;
    }
    for (std::size_t i = 0; i < kSteps.size(); ++i) {
        if (kSteps.at(i) == failure.text()) {
            return static_cast<int>(i);
        }
    }
    throw std::runtime_error("unknown step " + failure.text());
}

TEST_CASE("05-ble connected_mode") {
    const json::Value vectors = load_vectors("05-ble.json");
    const json::Value& reads = vectors["connected_mode"];
    REQUIRE(reads.size() == 29);
    Comparison comparison;
    for (const json::Value& read : reads.items()) {
        CAPTURE(read["value"].text());
        // The recording starts the read by itself, without a stock packet before it ("connect_wanted" stays 0).
        sensors::BleThermometer thermometer = thermometer_at(vectors["configured_address"].text(), kOriginalSensors);
        thermometer.start_read(kReadMs);
        const int steps = steps_done(read["failure"]);
        for (int step = 0; step < steps; ++step) {
            thermometer.read_step_done(kReadMs);
        }
        const std::vector<std::uint8_t> value = bytes_of(read["value"].text());
        bool accepted = false;
        if (read["failure"].is_null()) {
            accepted = thermometer.read_finished(kReadMs, value, read["rssi"].integer<std::int8_t>());
        } else {
            thermometer.read_failed(kReadMs);
        }
        comparison.same("accepted", flag_of(read["accepted"]), accepted);
        // The recorded pause starts when the connection has been closed.
        const std::uint32_t closed_ms = kReadMs + (steps > 0 ? sensors::ReadSchedule::kCloseDelayMs : 0);
        comparison.same("next_attempt_in_ms", read["next_attempt_in_ms"].integer<std::uint32_t>(),
                        thermometer.schedule().next_read_ms() - closed_ms);
        compare_state(comparison, read["after"], thermometer, kReadMs);
    }
    comparison.finish(29 * (2 + kComparisonsPerState));
}

}  // namespace
}  // namespace ot3::test
