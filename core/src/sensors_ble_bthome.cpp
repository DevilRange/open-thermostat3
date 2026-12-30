#include "ot3/sensors_ble_bthome.h"

#include <array>
#include <cstddef>
#include <optional>

namespace ot3::sensors {

namespace {

// The objects of BTHome v2, https://bthome.io/format/, looked up on 2026-12-30.
constexpr std::uint8_t kCounter = 0x00;
constexpr std::uint8_t kBatteryPercent = 0x01;
constexpr std::uint8_t kTemperature = 0x02;  // in 0.01 degrees
constexpr std::uint8_t kHumidity = 0x03;     // in 0.01 %
constexpr std::uint8_t kBatteryMv = 0x0C;
constexpr std::uint8_t kCoarseHumidity = 0x2E;     // in 1 %
constexpr std::uint8_t kCoarseTemperature = 0x45;  // in 0.1 degrees

/// Bytes of the value for each object up to the last one that we use; 0: not known or of variable length. The objects
/// come in rising order.
constexpr std::array<std::uint8_t, kCoarseTemperature + 1> kSizes = {
    1, 1, 2, 2, 3, 3, 2, 2, 2, 1, 3, 3, 2, 2, 2, 1,  // 0x00
    1, 1, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  // 0x10
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  // 0x20
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 2, 2, 4, 2,  // 0x30
    2, 2, 3, 2, 2, 2,                                // 0x40
};

std::size_t size_of(std::uint8_t object) {
    return object < kSizes.size() ? std::span(kSizes)[object] : 0;
}

struct Reading {
    std::optional<float> temperature_c;
    std::optional<std::uint16_t> humidity_raw;
    std::optional<std::uint16_t> battery_mv;
    std::optional<std::uint8_t> battery_percent;
    std::optional<std::uint8_t> counter;
};

template <class Value>
void keep_first(std::optional<Value>& place, Value value) {
    if (!place.has_value()) {
        place = value;
    }
}

float temperature_c(std::span<const std::uint8_t> value, float steps_per_c) {
    return static_cast<float>(static_cast<std::int16_t>(read_low_byte_first(value, 0))) / steps_per_c;
}

void take(Reading& reading, std::uint8_t object, std::span<const std::uint8_t> value) {
    constexpr float kStepsPerC = 100.0F;
    constexpr float kCoarseStepsPerC = 10.0F;
    switch (object) {
        case kCounter:
            keep_first(reading.counter, value.front());
            break;
        case kBatteryPercent:
            keep_first(reading.battery_percent, value.front());
            break;
        case kTemperature:
            keep_first(reading.temperature_c, temperature_c(value, kStepsPerC));
            break;
        case kCoarseTemperature:
            keep_first(reading.temperature_c, temperature_c(value, kCoarseStepsPerC));
            break;
        case kHumidity:
            keep_first(reading.humidity_raw, read_low_byte_first(value, 0));
            break;
        case kCoarseHumidity:
            keep_first(reading.humidity_raw, static_cast<std::uint16_t>(value.front() * kHumidityStepsPerPercent));
            break;
        case kBatteryMv:
            keep_first(reading.battery_mv, read_low_byte_first(value, 0));
            break;
        default:
            break;
    }
}

/// Nothing if an object goes beyond the end. An unknown one ends the reading. Not inline, so that its stack does not
/// add up with that of read_bthome().
[[gnu::noinline]] std::optional<Reading> read_objects(std::span<const std::uint8_t> objects) {
    Reading reading;
    while (!objects.empty()) {
        const std::size_t size = size_of(objects.front());
        if (size == 0) {
            break;
        }
        if (size >= objects.size()) {
            return std::nullopt;
        }
        take(reading, objects.front(), objects.subspan(1, size));
        objects = objects.subspan(1 + size);
    }
    return reading;
}

}  // namespace

ThermometerPacket read_bthome(std::span<const std::uint8_t> contents) {
    constexpr unsigned kVersionAndEncryption = 0b1110'0001;
    constexpr unsigned kVersion2Plain = 0b0100'0000;
    if (contents.empty() || (contents.front() & kVersionAndEncryption) != kVersion2Plain) {
        return {};
    }
    const std::optional<Reading> reading = read_objects(contents.subspan(1));
    if (!reading.has_value() || !reading->temperature_c.has_value()) {
        return {};
    }
    const std::uint16_t humidity_raw = reading->humidity_raw.value_or(0);
    return {
        .kind = PacketKind::BtHome,
        .values =
            {
                .temperature_c = *reading->temperature_c,
                .humidity_percent = whole_percent(humidity_raw),
                .battery_mv = reading->battery_mv.value_or(0),
                .battery_percent = reading->battery_percent.value_or(0),
                .tells_battery_mv = reading->battery_mv.has_value(),
                .tells_battery_percent = reading->battery_percent.has_value(),
            },
        .humidity_raw = humidity_raw,
        .counter = reading->counter.value_or(0),
        .is_empty = *reading->temperature_c == 0.0F && reading->humidity_raw == 0,
    };
}

}  // namespace ot3::sensors
