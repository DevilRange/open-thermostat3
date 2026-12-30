// The external sensor and pushed values as room sources: the parts of specs/vectors/05-sensors.json that are not about
// the built-in sensor. The classes are those of the control core.
#include <doctest/doctest.h>

#include <optional>
#include <string>

#include "original_behaviour.h"
#include "ot3/number_text.h"
#include "ot3/settings_pass.h"
#include "sensors_builtin_bench.h"
#include "sensors_vectors.h"

namespace ot3::test {
namespace {

/// The settings pass with every fix off and nothing on the bus of the built-in sensor.
class Sources {
public:
    explicit Sources(const control::SensorSettings& sensors) : pass(as_the_original()) {
        settings_.sensors = sensors;
        bus_.mode = BusStandIn::Mode::Silent;
    }
    void run(std::uint32_t now_ms) { (void)pass.run(now_ms, settings_, false, {}, bus_); }

    control::SettingsPass pass;

private:
    control::ControlSettings settings_;
    BusStandIn bus_;
};

void compare_room(Comparison& comparison, const json::Value& row, const control::RoomState& room) {
    comparison.same("room", true, is_rounded(row["room"].number(), room.raw_c));
    comparison.same("ready", flag_of(row["ready"]), room.ready);
    comparison.same("error", flag_of(row["error"]), room.failed);
}

/// What an external sensor that reports 20.0 gives after one pass with these offsets.
control::Orders external_at_20(const control::SensorSettings& sensors) {
    constexpr std::uint32_t kReportMs = 1000;
    Sources sources(sensors);
    sources.run(0);
    sources.pass.external().report(kReportMs, 20.0F);
    sources.run(kReportMs);
    return sources.pass.orders();
}

TEST_CASE("05-sensors external_as_room_sensor") {
    const json::Value vectors = load_vectors("05-sensors.json");
    Comparison comparison;
    Sources sources({.room_source = control::RoomSource::External});
    for (const json::Value& row : vectors["external_as_room_sensor"].items()) {
        const auto now_ms = row["at_ms"].integer<std::uint32_t>();
        CAPTURE(now_ms);
        if (row.has("sensor") && row["sensor"].text() != "nothing received") {
            sources.pass.external().report(now_ms, std::stof(row["sensor"].text()));
        }
        sources.run(now_ms);
        compare_room(comparison, row, sources.pass.orders().room);
    }
    comparison.finish(13 * 3);
}

TEST_CASE("05-sensors offsets of the external sensor") {
    const json::Value vectors = load_vectors("05-sensors.json");
    Comparison comparison;
    for (const json::Value& row : vectors["offsets"].items()) {
        const auto steps = row["offset_setting"].integer<std::int8_t>();
        CAPTURE(int{steps});
        const control::Orders room =
            external_at_20({.room_source = control::RoomSource::External, .room_offset_steps = steps});
        comparison.same("external_as_room_sensor", true,
                        is_rounded(row["external_as_room_sensor"].number(), room.room.raw_c));
        const control::Orders outside =
            external_at_20({.outside_source = control::OutsideSource::External, .outside_offset_steps = steps});
        comparison.same("external_as_outside_sensor", true,
                        is_rounded(row["external_as_outside_sensor"].number(), outside.outside_c));
    }
    const json::Value& both = vectors["external_used_for_both"];
    const control::Orders orders = external_at_20({
        .room_source = control::RoomSource::External,
        .outside_source = control::OutsideSource::External,
        .room_offset_steps = both["int_offset"].integer<std::int8_t>(),
        .outside_offset_steps = both["ext_offset"].integer<std::int8_t>(),
    });
    REQUIRE(both["sensor"].number() == 20.0);
    comparison.same("both, room", true, is_rounded(both["value"].number(), orders.room.raw_c));
    comparison.same("both, outside", true, is_rounded(both["value"].number(), orders.outside_c));
    comparison.finish((9 * 2) + 2);
}

TEST_CASE("05-sensors pushed_as_room_sensor") {
    const json::Value vectors = load_vectors("05-sensors.json");
    REQUIRE(vectors["pushed_as_room_sensor"].size() == 5);
    Comparison comparison;
    std::size_t expected_count = 0;
    for (const json::Value& sequence : vectors["pushed_as_room_sensor"].items()) {
        CAPTURE(sequence["name"].text());
        Sources sources({.room_source = control::RoomSource::Pushed});
        sources.run(0);
        control::PushedTemperature& pushed = sources.pass.pushed_room();
        for (const json::Value& row : sequence["steps"].items()) {
            const auto now_ms = row["at_ms"].integer<std::uint32_t>();
            CAPTURE(now_ms);
            if (row.has("text")) {
                const std::optional<float> number = control::parse_number(row["text"].text());
                const bool accepted = number.has_value() && pushed.push(now_ms, *number) == control::PushResult::Taken;
                comparison.same("accepted", flag_of(row["accepted"]), accepted);
                ++expected_count;
            }
            sources.run(now_ms);
            comparison.same("value", true, is_rounded(row["value"].number(), pushed.reading(now_ms).value_c));
            comparison.same("fresh", flag_of(row["fresh"]), pushed.reading(now_ms).good);
            compare_room(comparison, row, sources.pass.orders().room);
            expected_count += 5;
        }
    }
    CHECK(expected_count == (45 * 5) + 35);
    comparison.finish(expected_count);
}

}  // namespace
}  // namespace ot3::test
