// 03-pushed-values.json: from the MQTT message to the temperature that the control uses. The rules of the values are
// in control::PushedTemperature; here they run with every deviation off.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "control_rig.h"
#include "mqtt_bench.h"
#include "original_behaviour.h"
#include "ot3/mqtt_commands.h"

namespace {

using namespace ot3;
using ot3::json::Value;
using ot3::test::JsonComparison;
using ot3::test::kDevice;

const Value& vectors() {
    static const Value kVectors = ot3::test::load_vectors("03-pushed-values.json");
    return kVectors;
}

/// A thermostat that gets its temperatures by MQTT. The sources are chosen some time before the clock of the file
/// starts: in the case "nothing received" the wait of 120 s for a first value is over before the 119th second.
class PushedBench {
public:
    explicit PushedBench(std::uint32_t start_ms = 5000)
        : rig(ot3::test::as_the_original(), start_ms - kChosenBeforeMs) {
        choose(control::RoomSource::Pushed, control::OutsideSource::Pushed);
        rig.pass(0);
        rig.pass(kChosenBeforeMs);
    }

    void choose(control::RoomSource room, control::OutsideSource outside) {
        rig.settings.sensors.room_source = room;
        rig.settings.sensors.outside_source = outside;
        rig.change_settings();
    }

    /// True if the value was accepted.
    bool send(std::string_view name, std::string_view payload) {
        const mqtt::Order order = mqtt::take_message(*settings_, ot3::test::kRecipient,
                                                     {mqtt::Topics(kDevice, true).command(name).view(), payload, false},
                                                     {}, ot3::test::kCommandsOriginal);
        switch (order.kind) {
            case mqtt::Order::Kind::RoomTemperature:
                return rig.sensors.pushed_room().push(rig.now_ms, order.temperature_c) ==
                       ot3::control::PushResult::Taken;
            case mqtt::Order::Kind::OutsideTemperature:
                return rig.sensors.pushed_outside().push(rig.now_ms, order.temperature_c) ==
                       ot3::control::PushResult::Taken;
            default:
                return false;
        }
    }

    ot3::test::ControlRig rig;

private:
    static constexpr std::uint32_t kChosenBeforeMs = 4000;

    std::unique_ptr<settings::Settings> settings_ = std::make_unique<settings::Settings>();
};

/// NaN is null in the file.
Value number_of(float value) {
    return std::isnan(value) ? Value() : Value(static_cast<double>(value));
}
Value one_or_zero(bool value) {
    return Value(value ? 1.0 : 0.0);
}

TEST_CASE("03-pushed-values.json: expiry") {
    JsonComparison comparison;
    REQUIRE(vectors()["expiry"].size() == 4);
    for (const Value& run : vectors()["expiry"].items()) {
        const std::string& name = run["case"].text();
        PushedBench bench;
        if (name == "source not selected") {
            bench.choose(control::RoomSource::Builtin, control::OutsideSource::BoilerDefault);
            bench.rig.builtin.connected = false;
            bench.rig.pass(0);
        }
        if (name != "nothing received") {
            (void)bench.send("temperature", "21.5");
        }
        // In the case with /api/set the original was sent no outside value, or did not take it: spec 03c.
        if (name == "both by MQTT" || name == "source not selected") {
            (void)bench.send("outside_temperature", "5.5");
        }
        std::uint32_t passed_ms = 0;
        for (const Value& row : run["rows"].items()) {
            const auto at_ms = row[0].integer<std::uint32_t>();
            bench.rig.pass(at_ms - passed_ms);
            passed_ms = at_ms;
            const std::string place = name + " at " + std::to_string(at_ms);
            const control::Orders& orders = bench.rig.sensors.orders();
            const Value& expected = row[1];
            comparison.same(place + " room", expected["room"], number_of(orders.room.raw_c));
            comparison.same(place + " ready", expected["room_ready"], one_or_zero(orders.room.ready));
            comparison.same(place + " failed", expected["room_failed"], one_or_zero(orders.room.failed));
            comparison.same(place + " outside", expected["outside_used"], number_of(orders.outside_c));
            const bool connected = bench.rig.sensors.pushed_outside().reading(bench.rig.now_ms).good;
            comparison.same(place + " outside connected", expected["outside_connected"], Value(connected));
        }
    }
    comparison.finish(7 * 5);
}

TEST_CASE("03-pushed-values.json: values_in_sequence") {
    const Value& rows = vectors()["values_in_sequence"];
    REQUIRE(rows.size() == 17);
    JsonComparison comparison;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        for (const std::string name : {"temperature", "outside_temperature"}) {
            PushedBench bench;
            if (!rows[row][0].is_null()) {
                CHECK(bench.send(name, rows[row][0].text()));
            }
            for (const Value& step : rows[row][1].items()) {
                const std::string place = name + " row " + std::to_string(row) + ", " + step[0].text();
                const bool accepted = bench.send(name, step[0].text());
                comparison.same_text(place, step[1].text(), accepted ? "accepted" : "ignored");
                bench.rig.pass(0);
                const control::Orders& orders = bench.rig.sensors.orders();
                const float used_c = name == "temperature" ? orders.room.raw_c : orders.outside_c;
                // Before the first value the original uses 0.
                comparison.same(place, step[2].is_null() ? Value(0.0) : step[2], number_of(used_c));
            }
        }
    }
    comparison.finish(2 * 2 * 30);
}

TEST_CASE("03-pushed-values.json: counter_wrap") {
    const Value& rows = vectors()["counter_wrap"];
    REQUIRE(rows.size() == 14);
    JsonComparison comparison;
    std::string name;
    std::unique_ptr<PushedBench> bench;
    std::uint64_t passed_ms = 0;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        if (rows[row][0].text() != name) {
            name = rows[row][0].text();
            const bool wraps_soon = name.starts_with("counter wraps 30 s");
            bench = std::make_unique<PushedBench>(wraps_soon ? 0U - 30'000U : 5000U);
            CHECK(bench->send("temperature", "21.5"));
            passed_ms = 0;
        }
        const auto at_ms = rows[row][1].integer<std::uint64_t>();
        bench->rig.pass(static_cast<std::uint32_t>(at_ms - passed_ms));
        passed_ms = at_ms;
        const control::RoomState& room = bench->rig.room();
        const std::string place = name + " after " + std::to_string(at_ms);
        comparison.same(place + " room", rows[row][2]["room"], number_of(room.raw_c));
        comparison.same(place + " failed", rows[row][2]["room_failed"], one_or_zero(room.failed));
    }
    comparison.finish(13 * 2);
}

TEST_CASE("03-pushed-values.json: outside_before_any_value") {
    const Value& rows = vectors()["outside_before_any_value"];
    REQUIRE(rows.size() == 8);
    JsonComparison comparison;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        PushedBench bench;
        const auto source = static_cast<control::OutsideSource>(rows[row][0].integer<std::uint8_t>());
        bench.choose(control::RoomSource::Pushed, source);
        bench.rig.pass();
        comparison.same("source " + std::to_string(row - 1), rows[row][1],
                        number_of(bench.rig.sensors.orders().outside_c));
    }
    comparison.finish(7);
}

TEST_CASE("03-pushed-values.json: outside_from_opentherm") {
    const Value& rows = vectors()["outside_from_opentherm"];
    REQUIRE(rows.size() == 19);
    JsonComparison comparison;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        PushedBench bench;
        bench.choose(control::RoomSource::Pushed, control::OutsideSource::Boiler);
        bench.rig.readings.boiler = {.value_c = static_cast<float>(rows[row][0].number()),
                                     .valid = true,
                                     .usable = ot3::test::flag_of(rows[row][1]),
                                     .has_sensor = true};
        bench.rig.pass();
        comparison.same("row " + std::to_string(row), rows[row][2], number_of(bench.rig.sensors.orders().outside_c));
    }
    comparison.finish(18);
}

}  // namespace
