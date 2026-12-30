// The built-in sensor from its bytes to the room: its parts of specs/vectors/05-sensors.json (values rounded to four
// decimals), and the same rules in 01-sensors.json (exact bits).
#include "ot3/sensors_aht20.h"

#include <doctest/doctest.h>

#include <array>
#include <string>

#include "original_behaviour.h"
#include "ot3/settings_pass.h"
#include "sensors_builtin_bench.h"
#include "sensors_vectors.h"

namespace ot3::test {

MeasuringSensor::MeasuringSensor(float offset_k) : sensor_(as_the_original()) {
    sensor_.set_offset(offset_k);
}

void MeasuringSensor::measure(std::uint32_t temperature_raw, std::uint32_t humidity_raw) {
    constexpr std::uint32_t kPollMs = 5001;
    bus_.temperature_raw = temperature_raw;
    bus_.humidity_raw = humidity_raw;
    for (int poll = 0; poll < 2; ++poll) {  // one starts the measurement, one reads it
        sensor_.update(now_ms_);
        sensor_.poll(now_ms_, bus_);
        now_ms_ += kPollMs;
    }
}

namespace {

constexpr std::uint32_t kRaw21_5 = 374'866;  // 21.5 degrees, as in "aht20_conversion"
constexpr std::uint32_t kRaw25 = 393'216;
constexpr std::uint32_t kHumidity44 = 471'859;

TEST_CASE("05-sensors aht20_conversion") {
    constexpr std::uint32_t kRaw33 = 435'159;  // the reading before: 33 degrees, 10 %
    constexpr std::uint32_t kHumidity10 = 104'858;
    const json::Value vectors = load_vectors("05-sensors.json");
    REQUIRE(vectors["aht20_conversion"].size() == 17);
    Comparison comparison;
    for (const json::Value& row : vectors["aht20_conversion"].items()) {
        const auto temperature_raw = row["raw_temperature"].integer<std::uint32_t>();
        CAPTURE(temperature_raw);
        MeasuringSensor sensor;
        for (const char* state : {"before", "after"}) {
            const bool is_after = std::string_view(state) == "after";
            sensor.measure(is_after ? temperature_raw : kRaw33,
                           is_after ? row["raw_humidity"].integer<std::uint32_t>() : kHumidity10);
            comparison.same("temperature", true,
                            is_rounded(row[state]["temperature"].number(), sensor.sensor().reading().value_c));
            comparison.same("humidity", row[state]["humidity"].integer<int>(), sensor.sensor().humidity_percent());
            comparison.same("has_ever_worked", flag_of(row[state]["has_ever_worked"]), sensor.sensor().reading().ready);
        }
    }
    comparison.finish(17 * 6);
}

TEST_CASE("05-sensors offsets, built_in") {
    const json::Value vectors = load_vectors("05-sensors.json");
    REQUIRE(vectors["offsets"].size() == 9);
    Comparison comparison;
    for (const json::Value& row : vectors["offsets"].items()) {
        const auto steps = row["offset_setting"].integer<std::int8_t>();
        CAPTURE(int{steps});
        MeasuringSensor sensor(control::offset_from_steps(steps).value_or(0.0F));  // 0 was the offset before
        sensor.measure(kRaw21_5, 0);
        comparison.same("built_in", true, is_rounded(row["built_in"].number(), sensor.sensor().reading().value_c));
    }
    comparison.finish(9);
}

TEST_CASE("01-sensors builtin_conversion through the bytes, exact") {
    const json::Value vectors = load_vectors("01-sensors.json");
    Comparison comparison;
    for (const json::Value& row : vectors["builtin_conversion"]["rows"].items()) {
        const auto raw = row[0].integer<std::uint32_t>();
        CAPTURE(raw);
        const control::RawMeasurement measurement = sensors::decode_aht20_result(result_of(raw, 0));
        comparison.same("temperature", hexadecimal(row[1][0].text()),
                        bits_of(control::builtin_temperature(measurement.temperature_raw)));
    }
    comparison.finish(46);
}

/// One recorded timeline: a settings pass every 100 ms, and between two recorded rows nothing may change.
class Timeline {
public:
    explicit Timeline(Comparison& comparison) : comparison_(comparison), pass_(as_the_original()) {
        bus_.temperature_raw = kRaw21_5;
        bus_.humidity_raw = kHumidity44;
    }

    void run(const json::Value& timeline, std::uint32_t end_ms) {
        const std::string& name = timeline["name"].text();
        if (name.starts_with("sensor absent")) {
            bus_.mode = BusStandIn::Mode::Silent;
        } else if (name.starts_with("other source")) {
            settings_.sensors.room_source = control::RoomSource::Pushed;
        }
        const auto step_ms = timeline["step_ms"].integer<std::uint32_t>();
        const json::Value* expected = nullptr;
        std::size_t next = 0;
        const json::Value& steps = timeline["steps"];
        for (std::uint32_t now_ms = 0; now_ms <= end_ms; now_ms += step_ms) {
            for (; next < steps.size() && steps[next]["at_ms"].integer<std::uint32_t>() == now_ms; ++next) {
                if (steps[next].has("event")) {
                    apply(steps[next]["event"].text());
                } else {
                    expected = &steps[next];
                }
            }
            (void)pass_.run(now_ms, settings_, settings_changed_, {}, bus_);
            settings_changed_ = false;
            REQUIRE(expected != nullptr);
            CAPTURE(now_ms);
            compare(*expected);
        }
        CHECK(next == steps.size());
        comparison_.same("measurements_started", timeline["measurements_started"].integer<std::uint32_t>(),
                         bus_.starts);
    }

private:
    void choose(control::RoomSource source) {
        settings_.sensors.room_source = source;
        settings_changed_ = true;
    }

    void apply(const std::string& event) {
        if (event == "sensor connected" || event == "checksum right") {
            bus_.mode = BusStandIn::Mode::Works;
        } else if (event == "every transfer fails") {
            bus_.mode = BusStandIn::Mode::Silent;
        } else if (event == "sensor back at 25.0") {
            bus_.mode = BusStandIn::Mode::Works;
            bus_.temperature_raw = kRaw25;
        } else if (event == "checksum wrong, 25.0") {
            bus_.mode = BusStandIn::Mode::WrongChecksum;
            bus_.temperature_raw = kRaw25;
        } else if (event == "zeros") {
            bus_.temperature_raw = 0;
            bus_.humidity_raw = 0;
        } else if (event == "source changed to MQTT") {
            choose(control::RoomSource::Pushed);
        } else if (event == "source changed to built-in") {
            choose(control::RoomSource::Builtin);
        } else if (event == "source changed to built-in, sensor now at 25.0") {
            choose(control::RoomSource::Builtin);
            bus_.temperature_raw = kRaw25;
        } else {
            FAIL("unknown event: " << event);
        }
    }

    void compare(const json::Value& row) {
        const control::RoomState& room = pass_.orders().room;
        const control::SensorReading builtin = pass_.builtin().reading();
        comparison_.same("room", true, is_rounded(row["room"].number(), room.raw_c));
        comparison_.same("ready", flag_of(row["ready"]), room.ready);
        comparison_.same("error", flag_of(row["error"]), room.failed);
        comparison_.same("temperature", true, is_rounded(row["temperature"].number(), builtin.value_c));
        comparison_.same("humidity", row["humidity"].integer<int>(), pass_.builtin().humidity_percent());
        comparison_.same("has_ever_worked", flag_of(row["has_ever_worked"]), builtin.ready);
    }

    Comparison& comparison_;
    control::ControlSettings settings_;
    control::SettingsPass pass_;
    BusStandIn bus_;
    bool settings_changed_ = false;
};

TEST_CASE("05-sensors aht20_timelines") {
    // When each recording ended; the file does not say it, but the measurements are counted up to there.
    constexpr std::array<std::uint32_t, 7> kEndsMs = {25'000, 35'000, 330'000, 80'000, 60'000, 50'000, 220'000};
    const json::Value vectors = load_vectors("05-sensors.json");
    const json::Value& timelines = vectors["aht20_timelines"];
    REQUIRE(timelines.size() == kEndsMs.size());
    Comparison comparison;
    std::size_t passes = 0;
    for (std::size_t i = 0; i < kEndsMs.size(); ++i) {
        CAPTURE(timelines[i]["name"].text());
        Timeline(comparison).run(timelines[i], kEndsMs.at(i));
        passes += (kEndsMs.at(i) / 100) + 1;
    }
    comparison.finish((passes * 6) + kEndsMs.size());
}

TEST_CASE("01-sensors offsets of the built-in sensor, exact") {
    constexpr std::uint32_t kRaw = 0x5999A;  // named in the note of this part
    const json::Value vectors = load_vectors("01-sensors.json");
    Comparison comparison;
    for (const json::Value& row : vectors["offsets"]["rows"].items()) {
        if (row[0].integer<int>() != 0) {  // the room source is another sensor
            continue;
        }
        const auto steps = row[2].integer<std::int8_t>();
        CAPTURE(int{steps});
        MeasuringSensor sensor(control::offset_from_steps(steps).value_or(0.0F));
        sensor.measure(kRaw, 0);
        comparison.same("room used", hexadecimal(row[4][0].text()), bits_of(sensor.sensor().reading().value_c));
        comparison.same("offset", hexadecimal(row[6][0].text()), bits_of(sensor.sensor().offset()));
    }
    comparison.finish(36);
}

}  // namespace
}  // namespace ot3::test
