// What the STM32 says about itself (docs/features/F15, part A): when it is asked, and what the page gets.
#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>

#include "cases/long_run.h"
#include "cases/trace_lines.h"
#include "cases/unit_bench.h"
#include "ot3/app/application.h"
#include "scenarios.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "stm32_bytes.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::time_of;
using ot3::network::ChipReadings;

/// ID 1 with one byte 0.
const std::string kQuestion = R"("uart": 1, "data": "a0000100000000000060")";
/// The end of a pulse on the reset line.
const std::string kReleased = R"("gpio_set_level", "gpio": 13, "level": 1)";

double time_of_last(const Lines& trace, const std::string& text) {
    const auto line = std::ranges::find_if(trace.rbegin(), trace.rend(), [&](const std::string& candidate) {
        return candidate.find(text) != std::string::npos;
    });
    return line == trace.rend() ? -1.0 : time_of(*line);
}

/// The program gets 500 ms to start; then the next pass of the main loop asks.
void check_asked_after_release(const Lines& trace) {
    const double after_ms = time_of_last(trace, kQuestion) - time_of_last(trace, kReleased);
    CHECK(after_ms >= 500.0);
    CHECK(after_ms < 1'000.0);
}

std::optional<ChipReadings> read_chip(ot3::device_test::UnitBench& bench) {
    std::optional<ChipReadings> chip;
    CHECK(bench.unit().in_main_loop([&](ot3::network::MainLoop& main) {
        ot3::network::Readings readings;
        main.read(readings);
        chip = readings.chip;
    }));
    return chip;
}

void receive(ot3::RoomSide& room, std::uint32_t uptime) {
    for (const std::uint8_t byte : ot3::test::Stm32Bytes::status(7, uptime)) {
        CHECK_FALSE(room.take_byte(ot3::board::now_ms(), byte).has_value());
    }
}

}  // namespace

TEST_CASE("F15: the STM32 is asked for its status once after our start, whether it answers or not") {
    constexpr std::uint32_t kFiveMinutesMs = 300'000;
    for (const bool answers : {true, false}) {
        CAPTURE(answers);
        const Lines trace = ot3::device_test::run_application(
            [&](ot3::sim::Board& board) {
                if (!answers) {
                    board.disconnect_stm32();
                }
            },
            kFiveMinutesMs);
        CHECK(count(trace, kQuestion) == 1);
    }
}

TEST_CASE("F15: after a pulse the STM32 is asked again at once") {
    const auto app_with_pulse = [] {
        ot3::app::run_application({.screen = {}, .chip_restart = {.if_silent = true, .if_boiler_not_heard = false}});
    };
    const Lines trace = ot3::device_test::run(
        {.prepare = [](ot3::sim::Board& board) { board.disconnect_stm32(); }, .program = app_with_pulse}, 200'000);
    CHECK(count(trace, kQuestion) == 2);
    CHECK(time_of_last(trace, kReleased) > 90'000.0);
    check_asked_after_release(trace);
}

TEST_CASE("F15: after an update the STM32 is asked again at once") {
    const Lines trace = ot3::device_test::run_application(
        [](ot3::sim::Board& board) {
            ot3::device_test::Visits visits;
            visits.at(30'000, [](ot3::network::Unit& unit) {
                CHECK(unit.update_stm32(ot3::device_test::stm32_program()) == ot3::network::StmUpdate::Installed);
            });
            visits.add_to(board);
        },
        120'000);
    CHECK(count(trace, kQuestion) == 2);
    CHECK(time_of_last(trace, kReleased) > 31'000.0);
    check_asked_after_release(trace);
}

TEST_CASE("F15: a question that the driver did not take is asked again") {
    constexpr double kBlockedMs = 20'000;
    const Lines trace =
        ot3::device_test::run_application([](ot3::sim::Board& board) { board.block_uart_until(kBlockedMs); }, 40'000);
    CHECK(count(trace, kQuestion) == 1);
    CHECK(time_of_last(trace, kQuestion) >= kBlockedMs);
    CHECK(time_of_last(trace, kQuestion) < kBlockedMs + 500.0);
}

TEST_CASE("F15: the page gets the last answer of the STM32 as it was, and nothing from before a new question") {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    const ot3::sim::Board board(kernel);
    bool done = false;
    kernel.start_main([&] {
        const auto bench = std::make_unique<ot3::device_test::UnitBench>();
        bench->start();
        CHECK_FALSE(read_chip(*bench).has_value());
        bench->side.note_chip_asked();
        receive(bench->room, 90'500);
        ot3::board::wait_ms(10'000);
        const std::optional<ChipReadings> chip = read_chip(*bench);
        REQUIRE(chip.has_value());
        CHECK(chip->program_version == 7);
        CHECK(chip->raw_uptime == 90'500);
        receive(bench->room, 500);
        CHECK(read_chip(*bench)->raw_uptime == 500);
        bench->side.note_chip_asked();
        CHECK_FALSE(read_chip(*bench).has_value());
        done = true;
        kernel.end_task();
    });
    kernel.run_until(20'000);
    CHECK(done);
}
