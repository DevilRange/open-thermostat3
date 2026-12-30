// What the web page shows of MQTT, and what the broker is told about age and origin of the values, through the network
// and the application. The client itself: tests/network/mqtt_client_test.cpp.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "cases/apart.h"
#include "cases/unit_bench.h"
#include "error_text.h"
#include "json_printer.h"
#include "ot3/board/time.h"
#include "ot3/mqtt_live.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "state_answers.h"

namespace {

using ot3::board::now_ms;
using ot3::board::wait_ms;
using ot3::device_test::UnitBench;
using ot3::mqtt::LiveValues;
using ot3::network::JsonPrinter;
using ot3::network::MainLoop;
using ot3::network::Readings;
using ot3::settings::Id;
using ot3::sim::Board;
using Origin = ot3::control::CurveOutside::Origin;

void in_a_task(const std::function<void(Board&, UnitBench&)>& body) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    bool finished = false;
    kernel.start_main([&] {
        const auto bench = std::make_unique<UnitBench>();
        bench->start();
        body(board, *bench);
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(60'000);
    CHECK(finished);
}

LiveValues live(UnitBench& bench) {
    LiveValues values;
    CHECK(bench.unit().in_main_loop([&](MainLoop& main) { main.read(values); }));
    return values;
}

/// The answers of two requests, one after the other.
std::string answers(UnitBench& bench) {
    std::string text;
    CHECK(bench.unit().in_main_loop([&](MainLoop& main) {
        Readings readings;
        main.read(readings);
        for (const auto write : {ot3::network::write_sensor_config_state, ot3::network::write_config_state}) {
            static std::array<char, 8192> buffer;
            JsonPrinter json(buffer);
            json.open_object();
            write(json, main.settings(), readings);
            json.close_object();
            text += json.result().value_or("too long");
        }
    }));
    return text;
}

/// The line about errors while everything else is well.
std::string error_line(UnitBench& bench) {
    std::string text;
    bench.network.pass();
    CHECK(bench.unit().in_main_loop([&](MainLoop& main) {
        Readings readings;
        main.read(readings);
        readings.boiler.is_lost = false;
        readings.room_sensor.health = ot3::network::RoomSensorReadings::Health::Good;
        text = ot3::network::error_text(readings).text();
    }));
    return text;
}

class NoBuiltinSensor final : public ot3::control::BuiltinSensorPort {
    [[nodiscard]] bool initialise() override { return false; }
    [[nodiscard]] bool start_measurement() override { return false; }
    [[nodiscard]] ot3::control::RawMeasurement read_measurement() override { return {}; }
};

void settings_pass(UnitBench& bench, std::uint32_t at_ms) {
    NoBuiltinSensor builtin;
    static_cast<void>(bench.room.sensors().run(at_ms, ot3::app::control_settings(bench.values), true, {}, builtin));
}

}  // namespace

TEST_CASE("the page says why MQTT is not connected, and nothing while it is or while it is off") {
    ot3::device_test::apart([] {
        in_a_task([](Board& board, UnitBench& bench) {
            bench.network.start(bench.side);
            CHECK(error_line(bench).empty());
            board.mqtt() = {.in_use = true, .connected = false, .error = {}};
            CHECK(error_line(bench) == "MQTT error: Disconnected");
            board.mqtt().error = "TCP/TLS transport error";
            CHECK(error_line(bench) == "MQTT error: TCP/TLS transport error");
            board.mqtt() = {.in_use = true, .connected = true, .error = {}};
            CHECK(error_line(bench).empty());
        });
    });
}

TEST_CASE("the page tells where the broker's messages with temperatures are expected, also without MQTT") {
    in_a_task([](Board& /*board*/, UnitBench& bench) {
        // Spec 03d, 4.1 and 4.6; the simulated unit has the number 02:00:00:00:00:01.
        const std::string rest = "/cmnd/things/thermostat/properties/";
        for (const auto& [with_id, base] :
             {std::pair(true, "diyless_thermostat_020000000001"), std::pair(false, "diyless_thermostat")}) {
            INFO(base);
            bench.values.set<Id::MqttIdTopics>(with_id);
            const std::string text = answers(bench);
            CHECK(text.find("\"mqttSensorTopic\": \"" + (base + rest) + "temperature\"") != std::string::npos);
            CHECK(text.find("\"mqttOutsideSensorTopic\": \"" + (base + rest) + "outside_temperature\"") !=
                  std::string::npos);
        }
    });
}

TEST_CASE("the broker is told how old each value is, in whole seconds, and nothing if there was none") {
    in_a_task([](Board& /*board*/, UnitBench& bench) {
        auto& sensors = bench.room.sensors();
        bench.values.set<Id::TempSource>(1);
        bench.values.set<Id::OutTempSrc>(2);
        settings_pass(bench, now_ms());
        const LiveValues at_start = live(bench);
        for (const auto* const source : {&at_start.pushed_room, &at_start.pushed_outside, &at_start.wired,
                                         &at_start.diyless, &at_start.open_weather_map, &at_start.weather_api}) {
            CHECK_FALSE(source->last_seen_s.has_value());
        }
        sensors.weather_api().take(now_ms(), 7.0F, 5.0F);
        wait_ms(1'000);
        sensors.open_weather_map().take(now_ms(), 7.0F, 5.0F);
        wait_ms(1'000);
        sensors.diyless_weather().take(now_ms(), 7.0F, 5.0F);
        wait_ms(1'000);
        sensors.external().report(now_ms(), 18.5F);
        wait_ms(1'000);
        CHECK(sensors.pushed_outside().push(now_ms(), -4.5F) == ot3::control::PushResult::Taken);
        wait_ms(1'000);
        CHECK(sensors.pushed_room().push(now_ms(), 20.5F) == ot3::control::PushResult::Taken);
        wait_ms(1'900);
        const LiveValues later = live(bench);
        CHECK(later.pushed_room.last_seen_s == 1U);
        CHECK(later.pushed_outside.last_seen_s == 2U);
        CHECK(later.wired.last_seen_s == 3U);
        CHECK(later.diyless.last_seen_s == 4U);
        CHECK(later.open_weather_map.last_seen_s == 5U);
        CHECK(later.weather_api.last_seen_s == 6U);
        CHECK(later.pushed_room.connected);
        CHECK(later.pushed_room.temperature_c == 20.5F);
    });
}

TEST_CASE("the broker is told that the heating curve has to assume the outside temperature") {
    in_a_task([](Board& /*board*/, UnitBench& bench) {
        constexpr std::uint32_t kMinuteMs = 60'000;
        bench.values.set<Id::HeatingAlgo>(1);
        bench.values.set<Id::OutTempSrc>(2);
        settings_pass(bench, 1'000);
        CHECK(live(bench).curve_outside == Origin::None);
        settings_pass(bench, 17 * kMinuteMs);  // nothing has come in the time that a pushed value may take
        CHECK(live(bench).curve_outside == Origin::Assumed);
        CHECK(std::isnan(live(bench).outside_c));
        CHECK(bench.room.sensors().pushed_outside().push(17 * kMinuteMs, -4.5F) == ot3::control::PushResult::Taken);
        settings_pass(bench, (17 * kMinuteMs) + 100);
        CHECK(live(bench).curve_outside == Origin::Live);
        settings_pass(bench, 40 * kMinuteMs);
        CHECK(live(bench).curve_outside == Origin::Last);
    });
}
