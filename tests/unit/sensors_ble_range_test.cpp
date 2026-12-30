// Design decision 76 (docs/design-decisions.md): a Bluetooth thermometer that reports a temperature outside -40 to 85
// degrees has reported nothing. By packet in both formats, and over a connection.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "ot3/sensor_rules.h"
#include "sensors_ble_bench.h"

namespace ot3::sensors {
namespace {

using namespace test;
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t kStartMs = 5000;
constexpr std::uint32_t kMinuteMs = 60'000;
constexpr SensorDeviations kUnchecked = {.ble_range_checked = false};

std::uint8_t low(int number) {
    return static_cast<std::uint8_t>(static_cast<unsigned>(number) & 0xFFU);
}
std::uint8_t high(int number) {
    return low(static_cast<int>(static_cast<unsigned>(number) >> 8U));
}

/// 50 %, 3000 mV, 100 %.
Bytes custom_with(int hundredths_c, std::uint8_t counter) {
    Bytes data = custom_packet(counter);
    data[10] = low(hundredths_c);
    data[11] = high(hundredths_c);
    return data;
}

Bytes bthome_with(int hundredths_c, std::uint8_t counter) {
    return bthome_packet({0x00, counter, 0x02, low(hundredths_c), high(hundredths_c), 0x03, 0xA0, 0x0F});
}

/// 45 %, 3000 mV.
std::array<std::uint8_t, 5> read_with(int hundredths_c) {
    return {low(hundredths_c), high(hundredths_c), 0x2D, 0xB8, 0x0B};
}

struct Sample {
    int steps;  // of 0.01 degrees, or as the case says
    bool is_possible;
};
constexpr std::array<Sample, 11> kSamples = {{
    {-32768, false},
    {-30000, false},
    {-4500, false},
    {-4001, false},
    {-4000, true},
    {1, true},
    {8500, true},
    {8501, false},
    {12500, false},
    {13000, false},
    {32767, false},
}};

void check_sample(const Sample& sample, const SensorDeviations& deviations, Bytes (*packet)(int, std::uint8_t)) {
    CAPTURE(sample.steps);
    const bool is_taken = sample.is_possible || !deviations.ble_range_checked;
    const auto temperature_c = static_cast<float>(sample.steps) / 100.0F;
    BleThermometer thermometer = chosen(kStartMs, deviations);
    CHECK(send(thermometer, kStartMs, packet(sample.steps, 1)) == is_taken);
    CHECK(thermometer.is_ready() == is_taken);
    CHECK(thermometer.values().temperature_c == (is_taken ? temperature_c : 0.0F));
    CHECK(thermometer.take_refused_temperature() == (is_taken ? std::nullopt : std::optional(temperature_c)));
}

TEST_CASE("the limits in a packet, both included, and as the original without the fix") {
    for (const SensorDeviations& deviations : {SensorDeviations{}, kUnchecked}) {
        CAPTURE(deviations.ble_range_checked);
        for (const Sample& sample : kSamples) {
            check_sample(sample, deviations, custom_with);
            check_sample(sample, deviations, bthome_with);
        }
    }
}

TEST_CASE("the same limits in the coarse steps of BTHome, which reach ten times as far") {
    for (const Sample& tenths : {Sample{-32768, false}, Sample{-401, false}, Sample{-400, true}, Sample{850, true},
                                 Sample{851, false}, Sample{32767, false}}) {
        CAPTURE(tenths.steps);
        BleThermometer thermometer = chosen(kStartMs);
        const Bytes packet = bthome_packet({0x45, low(tenths.steps), high(tenths.steps)});
        CHECK(send(thermometer, kStartMs, packet) == tenths.is_possible);
    }
}

TEST_CASE("the limits of every way of measuring, as decided in no. 76") {
    const auto has = [](const control::TemperatureRange& range, float lowest_c, float highest_c) {
        return range.lowest_c == lowest_c && range.highest_c == highest_c;
    };
    CHECK(has(control::kBuiltinRange, -40.0F, 125.0F));
    CHECK(has(control::kExternalRange, -55.0F, 125.0F));
    CHECK(has(control::kWeatherRange, -50.0F, 85.0F));
    CHECK(has(control::kReportedRange, -40.0F, 85.0F));
}

/// A read whose value arrives, with an open connection.
bool read(BleThermometer& thermometer, std::uint32_t now_ms, int hundredths_c) {
    thermometer.start_read(now_ms);
    for (int step = 0; step < 3; ++step) {
        thermometer.read_step_done(now_ms);
    }
    return thermometer.read_finished(now_ms, read_with(hundredths_c), -70);
}

TEST_CASE("the limits over a connection; beyond them it is a failed read") {
    for (const SensorDeviations& deviations : {SensorDeviations{}, kUnchecked}) {
        CAPTURE(deviations.ble_range_checked);
        for (const Sample& sample : kSamples) {
            CAPTURE(sample.steps);
            const bool is_taken = sample.is_possible || !deviations.ble_range_checked;
            BleThermometer thermometer = chosen(kStartMs, deviations);
            CHECK_FALSE(send(thermometer, kStartMs, stock_packet()));
            CHECK(read(thermometer, kStartMs, sample.steps) == is_taken);
            CHECK(thermometer.is_ready() == is_taken);
            CHECK(thermometer.statistics().received() == (is_taken ? 1 : 0));
            CHECK(thermometer.statistics().lost() == (is_taken ? 0 : 1));
            CHECK(thermometer.schedule().next_read_ms() - kStartMs == (is_taken ? 120'500 : 2500));
        }
    }
}

TEST_CASE("over a connection the last value stays with its age, and the next read comes soon") {
    BleThermometer thermometer = chosen(kStartMs);
    CHECK_FALSE(send(thermometer, kStartMs, stock_packet()));
    CHECK(read(thermometer, kStartMs, 2000));
    const std::uint32_t second_ms = kStartMs + 120'500;
    CHECK_FALSE(read(thermometer, second_ms, 32700));
    CHECK(thermometer.values().temperature_c == 20.0F);
    CHECK(thermometer.is_good(second_ms));
    CHECK(thermometer.age_ms(second_ms) == 120'500);
    CHECK(thermometer.schedule().next_read_ms() == second_ms + 5500);
    CHECK(thermometer.take_refused_temperature() == 327.0F);
    CHECK(read(thermometer, second_ms + 5500, 2100));
    CHECK(thermometer.values().temperature_c == 21.0F);
    CHECK(thermometer.statistics().received() == 2);
    CHECK(thermometer.statistics().lost() == 1);
}

TEST_CASE("over a connection nothing but impossible values is a failure when the last good one is 240 s old") {
    BleThermometer thermometer = chosen(kStartMs);
    CHECK_FALSE(send(thermometer, kStartMs, stock_packet()));
    CHECK(read(thermometer, kStartMs, 2000));
    for (std::uint32_t passed_ms = 500; passed_ms <= 300'000; passed_ms += 500) {
        const std::uint32_t now_ms = kStartMs + passed_ms;
        thermometer.update(now_ms);
        if (thermometer.read_is_due(now_ms)) {
            CHECK_FALSE(read(thermometer, now_ms, -30000));
        }
        REQUIRE(thermometer.is_ready());
        REQUIRE(thermometer.is_good(now_ms) == (passed_ms <= 240'000));
    }
    CHECK(read(thermometer, kStartMs + 306'000, 2000));
    CHECK(thermometer.is_good(kStartMs + 306'000));
}

TEST_CASE("B162: each switch works without the other, by packet and over a connection") {
    Bytes empty = custom_with(0, 1);
    std::fill_n(empty.begin() + 12, 2, std::uint8_t{0});
    constexpr std::array<std::uint8_t, 5> kEmptyRead{};
    for (const bool is_range_checked : {true, false}) {
        CAPTURE(is_range_checked);
        const SensorDeviations deviations = {.empty_value_is_none = !is_range_checked,
                                             .ble_range_checked = is_range_checked};
        BleThermometer listened = chosen(kStartMs, deviations);
        CHECK(send(listened, kStartMs, empty) == is_range_checked);
        CHECK(send(listened, kStartMs, custom_with(-4001, 2)) == !is_range_checked);
        CHECK(send(listened, kStartMs, custom_with(8501, 3)) == !is_range_checked);
        CHECK(listened.take_refused_temperature().has_value() == is_range_checked);

        BleThermometer connected = chosen(kStartMs, deviations);
        CHECK_FALSE(send(connected, kStartMs, stock_packet()));
        connected.start_read(kStartMs);
        CHECK(connected.read_finished(kStartMs, kEmptyRead, -70) == is_range_checked);
        CHECK(read(connected, kStartMs + 200'000, -4001) == !is_range_checked);
        CHECK(read(connected, kStartMs + 400'000, 8501) == !is_range_checked);
        CHECK(connected.take_refused_temperature().has_value() == is_range_checked);
    }
}

/// All that the rest of the unit can ask of it.
void check_same(const BleThermometer& one, const BleThermometer& other, std::uint32_t now_ms) {
    CHECK(one.is_ready() == other.is_ready());
    CHECK(one.is_good(now_ms) == other.is_good(now_ms));
    CHECK(one.repeats_itself() == other.repeats_itself());
    CHECK(one.age_ms(now_ms) == other.age_ms(now_ms));
    CHECK(one.rssi_dbm() == other.rssi_dbm());
    CHECK(one.values().temperature_c == other.values().temperature_c);
    CHECK(one.values().humidity_percent == other.values().humidity_percent);
    CHECK(one.values().battery_mv == other.values().battery_mv);
    CHECK(one.values().battery_percent == other.values().battery_percent);
    CHECK(one.statistics().received() == other.statistics().received());
    CHECK(one.statistics().lost() == other.statistics().lost());
    CHECK(one.statistics().average_interval_ms() == other.statistics().average_interval_ms());
}

TEST_CASE("an impossible packet changes nothing, as if it had not arrived") {
    BleThermometer with = chosen(kStartMs);
    BleThermometer without = chosen(kStartMs);
    for (std::uint32_t number = 0; number < 60; ++number) {
        CAPTURE(number);
        const std::uint32_t now_ms = kStartMs + (number * 10'000);
        const auto counter = static_cast<std::uint8_t>(number);
        with.update(now_ms);
        without.update(now_ms);
        if (number % 7 == 3) {
            Bytes impossible = custom_with(number % 2 == 0 ? -30000 : 32700, counter);
            impossible[14] = 0x10;  // another voltage and battery level
            impossible[16] = 7;
            CHECK_FALSE(with.receive(now_ms, {.sender = kAddress, .rssi_dbm = -99, .data = impossible}));
        } else {
            CHECK(send(with, now_ms, custom_with(2000, counter)));
            CHECK(send(without, now_ms, custom_with(2000, counter)));
        }
        check_same(with, without, now_ms);
    }
    CHECK(with.statistics().lost() == 8);  // the counter shows that measurements were of no use
}

TEST_CASE("nothing but impossible packets, from the start and later: failed as if silent, until a good one") {
    BleThermometer from_start = chosen(kStartMs);
    BleThermometer later = chosen(kStartMs);
    CHECK(send(later, kStartMs, custom_with(2000, 0)));
    std::uint8_t counter = 0;
    for (std::uint32_t passed_ms = 0; passed_ms <= 10 * kMinuteMs; passed_ms += 2500) {
        const std::uint32_t now_ms = kStartMs + passed_ms;
        ++counter;
        for (BleThermometer* const each : {&from_start, &later}) {
            each->update(now_ms);
            CHECK_FALSE(send(*each, now_ms, custom_with(-4500, counter)));
        }
        REQUIRE_FALSE(from_start.is_good(now_ms));
        REQUIRE(from_start.is_ready() == (passed_ms > 180'000));
        REQUIRE(later.is_ready());
        REQUIRE(later.is_good(now_ms) == (passed_ms <= 180'000));
    }
    const std::uint32_t end_ms = kStartMs + (10 * kMinuteMs) + 2500;
    for (BleThermometer* const each : {&from_start, &later}) {
        CHECK(send(*each, end_ms, custom_with(2100, 0)));
        CHECK(each->is_good(end_ms));
        CHECK(each->values().temperature_c == 21.0F);
    }
}

TEST_CASE("B161: impossible values in between are no sign of life") {
    BleThermometer thermometer = chosen(kStartMs);
    CHECK(send(thermometer, kStartMs, custom_with(2000, 6)));
    std::uint32_t now_ms = kStartMs + 10'000;
    const std::uint32_t last_change_ms = now_ms;
    std::uint8_t counter = 100;
    while (now_ms - last_change_ms < 30 * kMinuteMs) {
        thermometer.update(now_ms);
        CHECK(send(thermometer, now_ms, custom_with(2000, 7)));
        CHECK_FALSE(thermometer.repeats_itself());
        CHECK_FALSE(send(thermometer, now_ms + 5000, custom_with(-4500, ++counter)));
        now_ms += 10'000;
    }
    CHECK(send(thermometer, now_ms, custom_with(2000, 7)));
    CHECK(thermometer.repeats_itself());
}

TEST_CASE("B163: an impossible value of the other format does not change the format") {
    BleThermometer bthome = chosen(kStartMs);
    CHECK(send(bthome, kStartMs, bthome_with(2000, 5)));
    CHECK_FALSE(send(bthome, kStartMs + 5000, custom_with(-4500, 200)));
    CHECK(bthome.take_refused_temperature() == -45.0F);  // the custom format would have counted
    CHECK(send(bthome, kStartMs + 10'000, bthome_with(2000, 6)));
    CHECK(bthome.statistics().received() == 2);
    CHECK(bthome.statistics().lost() == 0);

    BleThermometer custom = chosen(kStartMs);
    CHECK(send(custom, kStartMs, custom_with(2000, 5)));
    CHECK_FALSE(send(custom, kStartMs + 5000, bthome_with(-4500, 200)));
    CHECK_FALSE(custom.take_refused_temperature().has_value());  // BTHome would not have counted anyway
}

TEST_CASE("the log gets the first one, and the next only after a good one or another choice") {
    BleThermometer thermometer = chosen(kStartMs);
    CHECK_FALSE(send(thermometer, kStartMs, custom_with(-4500, 1)));
    CHECK_FALSE(send(thermometer, kStartMs, custom_with(13000, 2)));
    CHECK(thermometer.take_refused_temperature() == -45.0F);
    CHECK_FALSE(thermometer.take_refused_temperature().has_value());
    CHECK_FALSE(send(thermometer, kStartMs, custom_with(13000, 3)));
    CHECK_FALSE(thermometer.take_refused_temperature().has_value());
    CHECK(send(thermometer, kStartMs, custom_with(2000, 4)));
    CHECK_FALSE(thermometer.take_refused_temperature().has_value());
    CHECK_FALSE(send(thermometer, kStartMs, custom_with(13000, 5)));
    CHECK(thermometer.take_refused_temperature() == 130.0F);

    CHECK(thermometer.set_address(kStartMs, "a4:c1:38:01:02:04"));
    CHECK(thermometer.set_address(kStartMs, kConfigured));
    CHECK_FALSE(send(thermometer, kStartMs, custom_with(32700, 6)));
    CHECK(thermometer.set_address(kStartMs, "a4:c1:38:01:02:04"));
    CHECK_FALSE(thermometer.take_refused_temperature().has_value());  // it was about the thermometer before
}

TEST_CASE("a read of the thermometer before says nothing about the present one") {
    BleThermometer thermometer = chosen(kStartMs);
    CHECK_FALSE(send(thermometer, kStartMs, stock_packet()));
    thermometer.start_read(kStartMs);
    thermometer.read_step_done(kStartMs);
    CHECK(thermometer.set_address(kStartMs, "a4:c1:38:01:02:04"));
    CHECK_FALSE(thermometer.read_finished(kStartMs, read_with(-30000), -70));
    CHECK_FALSE(thermometer.take_refused_temperature().has_value());
}

}  // namespace
}  // namespace ot3::sensors
