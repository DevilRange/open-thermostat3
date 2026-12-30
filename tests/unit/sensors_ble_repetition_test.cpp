// A thermometer whose sensor chip has died: it repeats its last packet (B161) or sends 0.00 degrees and 0 % (B162).
// Above all, what must not count as a failure.
#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

#include "sensors_ble_bench.h"

namespace ot3::sensors {
namespace {

using namespace test;
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t kMinuteMs = 60'000;
constexpr std::uint32_t kHourMs = 60 * kMinuteMs;
constexpr std::uint32_t kStartMs = 5000;

/// A thermometer that has counted twice; the last change was at `now_ms`. From then on it sends what the test says.
struct Played {
    explicit Played(std::uint32_t start_ms = kStartMs, const SensorDeviations& deviations = {})
        : thermometer(chosen(start_ms, deviations)), now_ms(start_ms) {
        packet(0, custom_packet(6));
        packet(10'000, custom_packet(7));
    }

    void packet(std::uint32_t pause_ms, const Bytes& data) {
        now_ms += pause_ms;
        thermometer.update(now_ms);
        CHECK(send(thermometer, now_ms, data));
    }
    /// The same packet again and again. True if it had failed at any time.
    bool repeat(std::uint32_t duration_ms, std::uint32_t every_ms, const Bytes& data = custom_packet(7)) {
        bool has_failed = false;
        for (std::uint32_t passed_ms = every_ms; passed_ms <= duration_ms; passed_ms += every_ms) {
            packet(every_ms, data);
            has_failed = has_failed || thermometer.repeats_itself();
            REQUIRE(thermometer.is_good(now_ms) == !thermometer.repeats_itself());
        }
        return has_failed;
    }

    BleThermometer thermometer;
    std::uint32_t now_ms;
};

TEST_CASE("B161: after 30 minutes without any change it has failed, and one differing packet ends that") {
    Played played;
    CHECK_FALSE(played.repeat(30 * kMinuteMs - 2500, 2500));
    CHECK(played.repeat(2500, 2500));
    CHECK(played.thermometer.is_ready());
    CHECK_FALSE(played.thermometer.is_good(played.now_ms));
    CHECK(played.thermometer.age_ms(played.now_ms) == 0);
    CHECK(played.repeat(kHourMs, 2500));
    played.packet(2500, custom_packet(8));
    CHECK(played.thermometer.is_good(played.now_ms));
    CHECK_FALSE(played.repeat(30 * kMinuteMs - 2500, 2500, custom_packet(8)));  // the time starts anew
    CHECK(played.repeat(2500, 2500, custom_packet(8)));
}

TEST_CASE("B161: as the original, it stays good for ever") {
    Played played(kStartMs, kOriginal);
    CHECK_FALSE(played.repeat(24 * kHourMs, 10'000));
}

TEST_CASE("B161: any change is a sign of life, in the counter, temperature, humidity or voltage") {
    // Places in the packet: counter; both bytes of temperature, humidity and voltage.
    for (const std::size_t place : {17U, 10U, 11U, 12U, 13U, 14U, 15U}) {
        CAPTURE(place);
        Played played;
        Bytes changed = custom_packet(7);
        changed[place] ^= 1U;
        CHECK(played.repeat(31 * kMinuteMs, 10'000));
        played.packet(10'000, changed);
        CHECK(played.thermometer.is_good(played.now_ms));
        for (int half_hour = 0; half_hour < 4; ++half_hour) {
            CHECK_FALSE(played.repeat(29 * kMinuteMs, 10'000, changed));
            played.packet(10'000, custom_packet(7));
            changed[place] ^= 2U;
            played.packet(10'000, changed);
        }
    }
}

TEST_CASE("B161: a transmitter that has never counted does not fail, in a week") {
    BleThermometer thermometer = chosen(kStartMs);
    for (std::uint32_t now_ms = kStartMs; now_ms < 7 * 24 * kHourMs; now_ms += 30'000) {
        thermometer.update(now_ms);
        CHECK(send(thermometer, now_ms, custom_packet(9)));
        REQUIRE(thermometer.is_good(now_ms));
    }
    Bytes no_counter = bthome_packet({0x02, 0xD0, 0x07});
    BleThermometer bthome = chosen(kStartMs);
    for (std::uint32_t now_ms = kStartMs; now_ms < 24 * kHourMs; now_ms += 30'000) {
        bthome.update(now_ms);
        no_counter[6] ^= 1U;
        CHECK(send(bthome, now_ms - 10, no_counter));
        CHECK(send(bthome, now_ms, bthome_packet({0x02, 0xD0, 0x07})));
        REQUIRE(bthome.is_good(now_ms));
    }
}

TEST_CASE("B161: what it counted before another choice does not count") {
    Played played;
    played.thermometer.set_enabled(played.now_ms, false);
    played.thermometer.set_enabled(played.now_ms, true);
    CHECK_FALSE(played.repeat(3 * kHourMs, 10'000));
}

TEST_CASE("B161: a day in a room without any change of the values, at the slowest settings and with losses") {
    struct Setting {
        std::uint32_t packet_ms;
        std::uint32_t measurement_ms;
        int one_of;  // arrives
    };
    for (const Setting& setting : {Setting{2500, 10'000, 1}, Setting{10'000, 250'000, 1}, Setting{10'000, 250'000, 2},
                                   Setting{10'000, 250'000, 25}, Setting{1900, 60'000, 3}}) {
        CAPTURE(setting.packet_ms);
        CAPTURE(setting.one_of);
        BleThermometer thermometer = chosen(kStartMs);
        int number = 0;
        for (std::uint32_t passed_ms = 0; passed_ms < 24 * kHourMs; passed_ms += setting.packet_ms) {
            thermometer.update(kStartMs + passed_ms);
            if (++number % setting.one_of == 0) {
                const auto counter = static_cast<std::uint8_t>(passed_ms / setting.measurement_ms);  // also 255 to 0
                CHECK(send(thermometer, kStartMs + passed_ms, custom_packet(counter)));
            }
            REQUIRE_FALSE(thermometer.repeats_itself());
        }
    }
}

TEST_CASE("B161: a counter that has gone around while nothing was received is no repetition") {
    Played played;
    CHECK_FALSE(played.repeat(29 * kMinuteMs, 10'000));
    played.packet(5 * kMinuteMs + 1, custom_packet(7));  // 256 measurements could have been missed
    CHECK_FALSE(played.repeat(29 * kMinuteMs, 10'000));
    CHECK(played.repeat(kMinuteMs, 10'000));

    Played with_short_gap;
    CHECK_FALSE(with_short_gap.repeat(20 * kMinuteMs, 10'000));
    with_short_gap.packet(5 * kMinuteMs, custom_packet(7));
    CHECK_FALSE(with_short_gap.repeat(4 * kMinuteMs, 10'000));
    CHECK(with_short_gap.repeat(kMinuteMs, 10'000));

    Played failed;
    CHECK(failed.repeat(31 * kMinuteMs, 10'000));
    failed.packet(20 * kMinuteMs, custom_packet(7));  // a gap does not make it good
    CHECK(failed.thermometer.repeats_itself());
}

TEST_CASE("B161: at least 20 packets, however long it takes") {
    Played played;
    CHECK_FALSE(played.repeat(18 * 4 * kMinuteMs, 4 * kMinuteMs));  // 19 with the first one
    CHECK(played.repeat(4 * kMinuteMs, 4 * kMinuteMs));
}

TEST_CASE("B161: across the wrap of the counter of milliseconds") {
    Played played(std::uint32_t{0} - (15 * kMinuteMs));
    CHECK_FALSE(played.repeat(30 * kMinuteMs - 10'000, 10'000));
    CHECK(played.repeat(10'000, 10'000));

    Played silent;  // for 49.7 days, so that the time seems to stand still
    CHECK_FALSE(silent.repeat(29 * kMinuteMs, 10'000));
    for (int i = 0; i < 100; ++i) {
        silent.now_ms += 42'949'673;
        silent.thermometer.update(silent.now_ms);
    }
    CHECK_FALSE(silent.repeat(5 * kMinuteMs, 10'000));
}

TEST_CASE("B161: a value over a connection ends it, and such values never count as repeated") {
    Played played;
    CHECK(played.repeat(31 * kMinuteMs, 10'000));
    CHECK_FALSE(send(played.thermometer, played.now_ms, stock_packet()));
    for (int i = 0; i < 60; ++i) {
        read_value(played.thermometer, played.now_ms);
        CHECK_FALSE(played.thermometer.repeats_itself());
        CHECK(played.thermometer.is_good(played.now_ms));
        played.now_ms += 120'500;
        played.thermometer.update(played.now_ms);
    }
}

TEST_CASE("B161: with BTHome, too, where every second packet is the voltage only") {
    BleThermometer thermometer = chosen(kStartMs);
    CHECK(send(thermometer, kStartMs, bthome_values(1)));
    std::uint32_t now_ms = kStartMs + 10'000;
    const std::uint32_t last_change_ms = now_ms;
    while (now_ms - last_change_ms < 30 * kMinuteMs) {
        CHECK(send(thermometer, now_ms, bthome_values(2)));
        CHECK_FALSE(thermometer.repeats_itself());
        CHECK_FALSE(send(thermometer, now_ms + 2500, bthome_packet({0x00, 0x02, 0x0C, 0xC4, 0x0B, 0x10, 0x00})));
        now_ms += 5000;
    }
    CHECK(send(thermometer, now_ms, bthome_values(2)));
    CHECK(thermometer.repeats_itself());
}

Bytes custom_with(std::uint8_t temperature, std::uint8_t humidity_low, std::uint8_t humidity_high) {
    Bytes data = custom_packet(1);
    data[10] = temperature;
    data[11] = 0;
    data[12] = humidity_low;
    data[13] = humidity_high;
    return data;
}

TEST_CASE("B162: 0.00 degrees with 0 % is no value in a packet; everything near it is one") {
    BleThermometer fixed = chosen(kStartMs);
    CHECK_FALSE(send(fixed, kStartMs, custom_with(0, 0, 0)));
    CHECK_FALSE(fixed.is_ready());
    CHECK(send(fixed, kStartMs, custom_with(0, 100, 0)));  // 0.00 degrees, 1 %
    CHECK(send(fixed, kStartMs, custom_with(1, 0, 0)));    // 0.01 degrees, 0 %
    CHECK_FALSE(send(fixed, kStartMs + 1000, custom_with(0, 0, 0)));
    CHECK(fixed.age_ms(kStartMs + 1000) == 1000);
    CHECK(fixed.values().temperature_c == 0.01F);
    CHECK_FALSE(send(fixed, kStartMs, bthome_packet({0x02, 0, 0, 0x03, 0, 0})));
    CHECK_FALSE(send(fixed, kStartMs, bthome_packet({0x2E, 0, 0x45, 0, 0})));

    BleThermometer outdoors = chosen(kStartMs);
    CHECK(send(outdoors, kStartMs, bthome_packet({0x02, 0, 0})));  // it has no sensor for the humidity

    BleThermometer original = chosen(kStartMs, kOriginal);
    CHECK(send(original, kStartMs, custom_with(0, 0, 0)));
    CHECK(original.values().temperature_c == 0.0F);
}

TEST_CASE("B162: a dead chip is a failed thermometer, from the start after 180 s and later after the age limit") {
    BleThermometer from_start = chosen(kStartMs);
    BleThermometer later = chosen(kStartMs);
    CHECK(send(later, kStartMs, custom_packet(1)));
    for (std::uint32_t passed_ms = 0; passed_ms <= 200'000; passed_ms += 2500) {
        const std::uint32_t now_ms = kStartMs + passed_ms;
        for (BleThermometer* const each : {&from_start, &later}) {
            each->update(now_ms);
            CHECK_FALSE(send(*each, now_ms, custom_with(0, 0, 0)));
            CHECK_FALSE((each == &from_start && each->is_good(now_ms)));
        }
        REQUIRE(from_start.is_ready() == (passed_ms > 180'000));
        REQUIRE(later.is_good(now_ms) == (passed_ms <= 180'000));
    }
}

TEST_CASE("B162: over a connection it is a failed read") {
    constexpr std::array<std::uint8_t, 5> kNothing{};
    constexpr std::array<std::uint8_t, 5> kOnePercent = {0, 0, 1, 0, 0};
    constexpr std::array<std::uint8_t, 5> kOneStep = {1, 0, 0, 0, 0};
    for (const bool is_fixed : {true, false}) {
        CAPTURE(is_fixed);
        BleThermometer thermometer = chosen(kStartMs, {.empty_value_is_none = is_fixed});
        CHECK_FALSE(send(thermometer, kStartMs, stock_packet()));
        thermometer.start_read(kStartMs);
        CHECK(thermometer.read_finished(kStartMs, kNothing, -70) == !is_fixed);
        CHECK(thermometer.is_ready() == !is_fixed);
        CHECK(thermometer.schedule().next_read_ms() - kStartMs == (is_fixed ? 2000 : 120'500));
        for (const auto& value : {kOnePercent, kOneStep}) {
            thermometer.start_read(kStartMs + 200'000);
            CHECK(thermometer.read_finished(kStartMs + 200'000, value, -70));
        }
    }
}

}  // namespace
}  // namespace ot3::sensors
