// 01-sensors.json: the sensors and the choice of the outside temperature against the recorded original, with every
// deviation off.
#include <cstdint>
#include <string>
#include <vector>

#include "control_bench.h"
#include "original_behaviour.h"
#include "ot3/builtin_sensor.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace {

using namespace ot3::control;
using ot3::json::Value;
using ot3::test::as_the_original;
using ot3::test::Bench;
using ot3::test::Comparison;
using ot3::test::float_of;
using ot3::test::load_vectors;

/// The columns "room used, room valid, room ready, room error" from `first` on.
void compare_room(const Value& row, std::size_t first, const RoomState& room, Comparison& comparison) {
    comparison.same("room used", row[first], room.raw_c);
    comparison.same("room valid", row[first + 1], room.valid);
    comparison.same("room ready", row[first + 2], room.ready);
    comparison.same("room error", row[first + 3], room.failed);
}

TEST_CASE("01-sensors.json: pushed") {
    const Value vectors = load_vectors("01-sensors.json");
    Comparison comparison;
    Bench bench(as_the_original(), 5000);
    bench.settings.sensors.room_source = RoomSource::Pushed;
    std::size_t row = 0;
    for (const Value& entry : vectors["pushed"]["rows"].items()) {
        comparison.at("pushed", row++);
        bench.clock_ms = entry[0].integer<std::uint32_t>();
        if (!entry[1].is_null()) {
            const PushResult result = bench.sensors.pushed_room().push(bench.clock_ms, float_of(entry[1]));
            comparison.same("accepted", entry[2], result == PushResult::Taken);
        }
        bench.settings_pass();
        compare_room(entry, 3, bench.sensors.orders().room, comparison);
    }
    comparison.finish(928);
}

TEST_CASE("01-sensors.json: external") {
    const Value vectors = load_vectors("01-sensors.json");
    Comparison comparison;
    Bench bench(as_the_original(), 5000);
    bench.settings.sensors.room_source = RoomSource::External;
    std::size_t row = 0;
    for (const Value& entry : vectors["external"]["rows"].items()) {
        comparison.at("external", row++);
        if (!entry[0].is_null()) {
            bench.sensors.external().report(bench.clock_ms, float_of(entry[0]));
        }
        bench.settings_pass();
        const RoomState& room = bench.sensors.orders().room;
        comparison.same("room valid", entry[1], room.valid);
        comparison.same("room ready", entry[2], room.ready);
        comparison.same("room error", entry[3], room.failed);
        comparison.same("room used", entry[4], room.raw_c);
    }
    comparison.finish(52);
}

TEST_CASE("01-sensors.json: built-in") {
    constexpr std::uint32_t kPassMs = 50;
    const Value vectors = load_vectors("01-sensors.json");
    const std::vector<Value>& rows = vectors["builtin"]["rows"].items();
    Comparison comparison;
    Bench bench(as_the_original(), rows.front()[0].integer<std::uint32_t>());
    const std::uint32_t last_ms = rows.back()[0].integer<std::uint32_t>();
    std::size_t next = 0;
    std::size_t passes = 0;
    for (; bench.clock_ms <= last_ms; bench.clock_ms += kPassMs) {
        ++passes;
        if (next < rows.size() && rows[next][0].integer<std::uint32_t>() == bench.clock_ms) {
            const Value& behaviour = rows[next][1];
            if (behaviour.is_null()) {
                bench.builtin.raw.reset();
            } else if (behaviour.type() == Value::Type::Array) {
                bench.builtin.raw = behaviour[0].integer<std::uint32_t>();
            } else if (behaviour.text() == "fail") {
                bench.builtin.raw.reset();
            } else {
                REQUIRE(behaviour.text() == "same");
            }
            ++next;
        }
        bench.settings_pass();
        // Rows are listed only when something changes, so the last one holds until the next.
        comparison.at("builtin", bench.clock_ms);
        compare_room(rows[next - 1], 2, bench.sensors.orders().room, comparison);
    }
    CHECK(next == rows.size());
    comparison.finish(4 * passes);
}

TEST_CASE("01-sensors.json: conversion of the built-in sensor") {
    const Value vectors = load_vectors("01-sensors.json");
    Comparison comparison;
    for (const Value& entry : vectors["builtin_conversion"]["rows"].items()) {
        const auto raw = entry[0].integer<std::uint32_t>();
        comparison.at("raw", raw);
        comparison.same("temperature", entry[1], builtin_temperature(raw));
    }
    comparison.finish(46);
}

TEST_CASE("01-sensors.json: offsets") {
    const Value vectors = load_vectors("01-sensors.json");
    Comparison comparison;
    std::size_t row = 0;
    for (const Value& entry : vectors["offsets"]["rows"].items()) {
        comparison.at("offsets", row++);
        Bench bench(as_the_original(), 5000);
        bench.builtin.raw = 0x5999A;
        SensorSettings& sensors = bench.settings.sensors;
        sensors.room_source = static_cast<RoomSource>(entry[0].integer<int>());
        sensors.outside_source = static_cast<OutsideSource>(entry[1].integer<int>());
        sensors.room_offset_steps = entry[2].integer<std::int8_t>();
        sensors.outside_offset_steps = entry[3].integer<std::int8_t>();
        for (int pass = 0; pass < 3; ++pass) {  // enough for contact, start and reading of the built-in sensor
            bench.settings_pass();
            bench.sensors.external().report(bench.clock_ms, 20.3F);
            bench.clock_ms += 6000;
        }
        bench.settings_pass();
        comparison.same("room used", entry[4], bench.sensors.orders().room.raw_c);
        comparison.same("offset external", entry[5], bench.sensors.external().offset());
        comparison.same("offset built-in", entry[6], bench.sensors.builtin().offset());
    }
    comparison.finish(108);
}

TEST_CASE("01-sensors.json: outside") {
    const Value vectors = load_vectors("01-sensors.json");
    Comparison comparison;
    std::size_t row = 0;
    for (const Value& entry : vectors["outside"]["rows"].items()) {
        comparison.at("outside", row++);
        Bench bench(as_the_original(), 5000);
        SensorSettings& sensors = bench.settings.sensors;
        sensors.outside_source = static_cast<OutsideSource>(entry[0].integer<int>());
        sensors.use_feels_like = entry[1].number() != 0;
        sensors.outside_offset_steps = entry[2].integer<std::int8_t>();
        bench.settings_pass();
        bench.sensors.external().report(bench.clock_ms, 3.25F);
        (void)bench.sensors.pushed_outside().push(bench.clock_ms, 7.5F);
        bench.sensors.diyless_weather().take(bench.clock_ms, 11.0F, 11.5F);
        bench.sensors.open_weather_map().take(bench.clock_ms, 12.0F, 12.5F);
        bench.sensors.weather_api().take(bench.clock_ms, 13.0F, 13.5F);
        if (!entry[3].is_null()) {
            bench.answer(ot3::link::MessageType::ReadAck, ot3::link::data_id::kOutsideTemperature,
                         ot3::link::to_f88(float_of(entry[3])));
        }
        bench.settings_pass();
        comparison.same("outside", entry[4], bench.sensors.orders().outside_c);
    }
    comparison.finish(224);
}

}  // namespace
