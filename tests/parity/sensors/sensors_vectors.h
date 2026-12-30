#pragma once

#include <doctest/doctest.h>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "ot3/sensors_ble_thermometer.h"
#include "vectors.h"

namespace ot3::test {

/// Counts comparisons, so that a vector file without entries cannot pass.
class Comparison {
public:
    template <typename Expected, typename Actual>
    void same(const char* what, const Expected& expected, const Actual& actual) {
        ++count_;
        CHECK_MESSAGE(expected == actual, what);
    }
    void finish(std::size_t expected_count) const { CHECK(count_ == expected_count); }

private:
    std::size_t count_ = 0;
};

/// Every fix off.
inline constexpr sensors::SensorDeviations kOriginalSensors = {
    .failure_lasts_until_value = false,
    .silence_from_start_fails = false,
    .unplanned_read_is_due = false,
    .repeating_thermometer_fails = false,
    .empty_value_is_none = false,
    .ble_range_checked = false,
    .reads_bthome = false,
};

/// A thermometer with this address, chosen as the source at the time 0.
inline sensors::BleThermometer thermometer_at(std::string_view address, const sensors::SensorDeviations& deviations) {
    sensors::BleThermometer thermometer(deviations);
    REQUIRE(thermometer.set_address(0, address));
    thermometer.set_enabled(0, true);
    return thermometer;
}

inline std::uint32_t bits_of(float value) {
    return std::bit_cast<std::uint32_t>(value);
}

/// "a4:c1:38:01:02:03"
inline sensors::BleAddress address_of(std::string_view text) {
    constexpr std::size_t kCharactersPerByte = 3;
    sensors::BleAddress address;
    if (text.size() != (kCharactersPerByte * address.bytes.size()) - 1) {
        throw std::runtime_error("not an address: " + std::string(text));
    }
    for (std::size_t i = 0; i < address.bytes.size(); ++i) {
        address.bytes.at(i) = static_cast<std::uint8_t>(hexadecimal(text.substr(i * kCharactersPerByte, 2)));
    }
    return address;
}

/// The state that all parts of 05-ble.json give as "after": 12 comparisons.
inline void compare_state(Comparison& comparison, const json::Value& after, const sensors::BleThermometer& thermometer,
                          std::uint32_t now_ms) {
    const bool has_values = flag_of(after["ready"]);
    const std::uint32_t last_seen_ms = has_values ? now_ms - thermometer.age_ms(now_ms) : 0;
    const sensors::ThermometerValues& values = thermometer.values();
    comparison.same("ready", has_values, thermometer.is_ready());
    comparison.same("temperature", hexadecimal(after["temperature_bits"].text()), bits_of(values.temperature_c));
    comparison.same("humidity", after["humidity"].integer<int>(), values.humidity_percent);
    comparison.same("battery_mv", after["battery_mv"].integer<int>(), values.battery_mv);
    comparison.same("battery_level", after["battery_level"].integer<int>(), values.battery_percent);
    comparison.same("rssi", after["rssi"].integer<int>(), thermometer.rssi_dbm());
    comparison.same("last_seen_ms", after["last_seen_ms"].integer<std::uint32_t>(), last_seen_ms);
    comparison.same("avg_interval_ms", after["avg_interval_ms"].integer<std::uint32_t>(),
                    thermometer.statistics().average_interval_ms());
    comparison.same("received", after["received"].integer<std::uint32_t>(), thermometer.statistics().received());
    comparison.same("lost", after["lost"].integer<std::uint32_t>(), thermometer.statistics().lost());
    comparison.same("loss_percent", after["loss_percent"].integer<std::uint32_t>(),
                    thermometer.statistics().loss_percent());
    comparison.same("connect_wanted", flag_of(after["connect_wanted"]), thermometer.schedule().is_on());
}

inline constexpr std::size_t kComparisonsPerState = 12;

}  // namespace ot3::test
