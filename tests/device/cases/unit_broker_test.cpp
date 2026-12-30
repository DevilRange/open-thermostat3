// What the broker of the smart home gets from the application: values, the kept integral and the OpenTherm log.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cases/unit_bench.h"
#include "ot3/mqtt_live.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "traffic_log.h"

namespace {

using ot3::device_test::UnitBench;
using ot3::link::TrafficEntry;
using ot3::mqtt::LiveValues;
using ot3::network::MainLoop;

void in_a_task(const std::function<void()>& body) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    const ot3::sim::Board board(kernel);
    bool finished = false;
    kernel.start_main([&] {
        body();
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(1'000);
    CHECK(finished);
}

LiveValues read(UnitBench& bench) {
    LiveValues values;
    CHECK(bench.unit().in_main_loop([&](MainLoop& main) { main.read(values); }));
    return values;
}

std::string integral_to_send(UnitBench& bench) {
    std::string text;
    CHECK(bench.unit().in_main_loop([&](MainLoop& main) {
        std::array<char, MainLoop::kLongestIntegral> buffer{};
        text = main.integral_to_send(buffer);
    }));
    return text;
}

/// A sensor that nobody has connected.
class NoBuiltinSensor final : public ot3::control::BuiltinSensorPort {
    [[nodiscard]] bool initialise() override { return false; }
    [[nodiscard]] bool start_measurement() override { return false; }
    [[nodiscard]] ot3::control::RawMeasurement read_measurement() override { return {}; }
};

std::vector<std::uint32_t> words_of(std::span<const TrafficEntry> entries) {
    std::vector<std::uint32_t> words;
    for (const TrafficEntry& entry : entries) {
        words.push_back(entry.word);
    }
    return words;
}

}  // namespace

TEST_CASE("the broker gets what is known, and nothing is made up for the rest") {
    in_a_task([] {
        const auto bench = std::make_unique<UnitBench>();
        bench->start();
        const LiveValues at_start = read(*bench);
        CHECK_FALSE(at_start.room.ready);
        CHECK(at_start.room_filtered_c == 0.0F);
        CHECK_FALSE(at_start.boiler_lost);  // it has a minute to show up
        CHECK_FALSE(at_start.integral.has_value());
        CHECK_FALSE(at_start.integral_restored);
        CHECK_FALSE(at_start.wired_c.has_value());
        CHECK_FALSE(at_start.builtin_c.has_value());
        CHECK_FALSE(at_start.bluetooth.has_value());
        CHECK(at_start.builtin.selected);
        CHECK_FALSE(at_start.builtin.connected);
        CHECK_FALSE(at_start.display.lit);  // there are no pages
        CHECK(at_start.display.level == 0);

        // The wired sensor for the room, a pushed temperature for the outside
        bench->values.set<ot3::settings::Id::TempSource>(3);
        bench->values.set<ot3::settings::Id::OutTempSrc>(2);
        NoBuiltinSensor builtin;
        auto& sensors = bench->room.sensors();
        const auto settings_pass = [&](std::uint32_t now_ms) {
            static_cast<void>(sensors.run(now_ms, ot3::app::control_settings(bench->values), true, {}, builtin));
        };
        settings_pass(100);
        CHECK(std::isnan(read(*bench).outside_c));  // chosen, but nothing has come yet
        sensors.external().report(200, 18.5F);
        CHECK(sensors.pushed_outside().push(200, -4.5F) == ot3::control::PushResult::Taken);
        settings_pass(300);
        const LiveValues with_sensors = read(*bench);
        CHECK(with_sensors.room.raw_c == 18.5F);
        CHECK(with_sensors.outside_c == -4.5F);
        CHECK(with_sensors.wired.selected);
        CHECK(with_sensors.wired.connected);
        CHECK(with_sensors.wired.temperature_c == 18.5F);
        CHECK(with_sensors.wired_c == 18.5F);
        CHECK(with_sensors.pushed_outside.selected);
        CHECK(with_sensors.pushed_outside.connected);
        CHECK(with_sensors.pushed_outside.temperature_c == -4.5F);
        CHECK_FALSE(with_sensors.builtin.selected);
        CHECK_FALSE(with_sensors.pushed_room.connected);
        CHECK(std::isnan(with_sensors.pushed_room.temperature_c));

        // A report of the STM32 without a wired sensor: brightness 120
        constexpr auto kReport = std::to_array<std::uint8_t>(
            {0xA0, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x0F,
             0x0F, 0x07, 0x0F, 0x04, 0x05, 0x07, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60});
        for (const std::uint8_t byte : kReport) {
            static_cast<void>(bench->room.take_byte(400, byte));
        }
        CHECK(read(*bench).display.ambient_light == 120);
        CHECK_FALSE(read(*bench).wired_c.has_value());
        sensors.external().report(500, 18.5F);

        // The page gets the same
        ot3::network::Readings page;
        CHECK(bench->unit().in_main_loop([&](MainLoop& main) { main.read(page); }));
        CHECK(page.outside.selected_c == -4.5F);
        CHECK(page.outside.pushed.enabled);
        CHECK(page.outside.pushed.connected);
        CHECK(page.outside.pushed.temperature_c == -4.5F);
        CHECK(page.outside.wired.connected);
        CHECK(page.outside.wired.temperature_c == 18.5F);
        CHECK_FALSE(page.outside.wired.warning);
        CHECK_FALSE(page.outside.diyless.enabled);
        CHECK_FALSE(page.outside.diyless.connected);

        bench->values.set<ot3::settings::Id::TempSource>(2);
        const LiveValues with_bluetooth = read(*bench);
        REQUIRE(with_bluetooth.bluetooth.has_value());
        CHECK_FALSE(with_bluetooth.bluetooth->connected);
        CHECK_FALSE(with_bluetooth.wired.selected);
        CHECK(with_bluetooth.wired.connected);
    });
}

TEST_CASE("the integral goes to the broker once when it is due, with the time, and comes back from there") {
    constexpr std::uint32_t kNowS = 1'770'000'000;
    in_a_task([] {
        const auto bench = std::make_unique<UnitBench>();
        bench->start();
        bench->boiler.start(0, {});
        bench->boiler.start_keeping_integral(ot3::control::RestartCause::Other);
        bench->input.unix_time_s = kNowS;
        bench->input.network = true;
        CHECK(bench->unit().in_main_loop(
            [](MainLoop& main) { main.take_integral_message("47.2500;" + std::to_string(kNowS - 60)); }));
        std::uint32_t now_ms = 0;
        const auto work_until = [&](std::uint32_t end_ms) {
            for (; now_ms < end_ms; now_ms += 250) {
                static_cast<void>(bench->main_loop_and_boiler(now_ms));
            }
        };
        work_until(5'000);
        const LiveValues restored = read(*bench);
        CHECK(restored.integral_restored);
        CHECK(restored.integral == 47.25F);
        CHECK(integral_to_send(*bench) == "47.2500;" + std::to_string(kNowS));
        CHECK(integral_to_send(*bench).empty());

        CHECK(bench->unit().in_main_loop([](MainLoop& main) { CHECK(main.set_integral(51.0F)); }));
        bench->input.unix_time_s = kNowS + 7;
        work_until(6'000);
        CHECK(bench->unit().in_main_loop([](MainLoop& main) {
            std::array<char, 3> too_small{};
            CHECK(main.integral_to_send(too_small).empty());
        }));
    });
}

TEST_CASE("words are collected for the broker only on demand; what was sent goes, what came meanwhile stays") {
    in_a_task([] {
        const auto bench = std::make_unique<UnitBench>();
        bench->start();
        bench->boiler.start(0, {});
        const auto waiting = [&] {
            std::vector<TrafficEntry> entries;
            CHECK(bench->unit().in_main_loop([&](MainLoop& main) {
                const auto log = main.traffic_log();
                entries.assign(log.begin(), log.end());
            }));
            return entries;
        };
        CHECK(bench->main_loop_and_boiler(500).send);
        CHECK(waiting().empty());
        bench->values.set<ot3::settings::Id::OtMqttOut>(std::uint8_t{1});
        bench->side.work();
        std::uint32_t now_ms = 1'000;
        auto pass = bench->main_loop_and_boiler(now_ms);
        while (!pass.send && now_ms < 5'000) {  // the boiler has not answered the first word
            now_ms += 100;
            pass = bench->main_loop_and_boiler(now_ms);
        }
        REQUIRE(pass.send);
        constexpr std::uint32_t kAnswer = 0x40192D00U;
        bench->boiler.take_answer(now_ms + 100, {.word = kAnswer, .status = ot3::link::answer_status::kSuccess});
        const std::vector<TrafficEntry> entries = waiting();
        CHECK(words_of(entries) == std::vector{pass.word, kAnswer});
        REQUIRE(entries.size() == 2);
        CHECK_FALSE(entries[0].from_boiler);
        CHECK(entries[1].from_boiler);
        CHECK(entries[1].time_ms > entries[0].time_ms);
        CHECK(bench->unit().in_main_loop([](MainLoop& main) { main.drop_traffic_log(1); }));
        bench->values.set<ot3::settings::Id::OtMqttOut>(std::uint8_t{0});
        bench->side.work();
        static_cast<void>(bench->main_loop_and_boiler(now_ms + 2'000));
        CHECK(words_of(waiting()) == std::vector{kAnswer});  // stays until the log is switched on again
    });
}

TEST_CASE("a full log loses its oldest words, and sending takes away only what was sent") {
    in_a_task([] {
        ot3::app::TrafficLog::Memory memory;
        ot3::app::TrafficLog log(memory);
        std::uint32_t next = 0;
        const auto add = [&](int count) {
            for (int i = 0; i < count; ++i, ++next) {
                log.add({.time_ms = next, .word = next, .from_boiler = false});
            }
        };
        log.collect(true);
        add(55);
        auto waiting = log.waiting();
        REQUIRE(waiting.size() == 50);
        CHECK(waiting.front().word == 5);
        CHECK(waiting.back().word == 54);
        add(10);  // pushes out 5 to 14, which are in the copy
        log.drop(20);
        waiting = log.waiting();
        REQUIRE(waiting.size() == 40);
        CHECK(waiting.front().word == 25);
        add(30);  // pushes out more than the copy will take away
        log.drop(3);
        waiting = log.waiting();
        REQUIRE(waiting.size() == 50);
        CHECK(waiting.front().word == 45);
        log.drop(50);
        CHECK(log.waiting().empty());
        log.drop(1);
        CHECK(log.waiting().empty());
    });
}

TEST_CASE("after a restart no old word is in the log, whatever its memory holds") {
    in_a_task([] {
        ot3::app::TrafficLog::Memory memory;
        const TrafficEntry old{.time_ms = 90, .word = 0x300, .from_boiler = true};
        {
            ot3::app::TrafficLog before(memory);
            before.collect(true);
            before.add(old);
            REQUIRE(before.waiting().size() == 1);
            before.add(old);  // stays in the queue
        }
        memory.kept.fill(old);
        memory.arriving.fill(0xA5);
        ot3::app::TrafficLog log(memory);
        CHECK(log.waiting().empty());
        log.add({.time_ms = 10, .word = 0x100, .from_boiler = false});
        CHECK(log.waiting().empty());  // nobody asks for it yet
        log.collect(true);
        log.add({.time_ms = 20, .word = 0x200, .from_boiler = false});
        CHECK(words_of(log.waiting()) == std::vector<std::uint32_t>{0x200});
        CHECK(memory.kept[1].word == 0);
    });
}
