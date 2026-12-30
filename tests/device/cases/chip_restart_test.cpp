// The restart pulse for an STM32 that seems to hang (docs/features/F13, part 2). When it is due is tested in core/.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "cases/trace_lines.h"
#include "ot3/app/application.h"
#include "ot3/board/stm_link.h"
#include "scenarios.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::board::StmLink;
using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::time_of;
using ot3::device_test::time_of_first;

const std::string kReset = R"("gpio_set_level", "gpio": 13, "level": 0)";
const std::string kReleased = R"("gpio_set_level", "gpio": 13, "level": 1)";
constexpr std::uint32_t kFiveMinutesMs = 300'000;

void silent_stm32(ot3::sim::Board& board) {
    board.disconnect_stm32();
}

void app_with_pulse() {
    ot3::app::run_application({.screen = {}, .chip_restart = {.if_silent = true, .if_boiler_not_heard = false}});
}

/// The calls of the pins and the UART from the first one on that pulls the reset line down.
std::vector<std::string> calls_of_pulse(const Lines& trace) {
    constexpr std::array kNames{"gpio_set_level", "uart_driver_delete",        "uart_driver_install",
                                "uart_set_pin",   "uart_set_wakeup_threshold", "uart_param_config"};
    std::vector<std::string> calls;
    bool has_begun = false;
    for (const std::string& line : trace) {
        has_begun = has_begun || line.find(kReset) != std::string::npos;
        for (const std::string name : kNames) {
            if (has_begun && line.find('"' + name + '"') != std::string::npos) {
                calls.push_back(name);
            }
        }
        if (!calls.empty() && calls.back() == "uart_set_wakeup_threshold") {
            break;
        }
    }
    return calls;
}

}  // namespace

TEST_CASE("the firmware as it is never gives the STM32 a pulse, however long it is silent") {
    const Lines trace = ot3::device_test::run_application(silent_stm32, kFiveMinutesMs);
    CHECK(count(trace, kReset) == 0);
    CHECK(count(trace, "uart_driver_delete") == 0);
    CHECK(count(trace, "esp_restart") == 0);
}

TEST_CASE("switched on: one pulse after 90 s of silence, with the calls at the end of an update, then more words") {
    const Lines trace = ot3::device_test::run({.prepare = silent_stm32, .program = app_with_pulse}, kFiveMinutesMs);
    REQUIRE(count(trace, kReset) == 1);  // the next one is due after 10 minutes
    const double pulse_ms = time_of_first(trace, kReset);
    CHECK(pulse_ms > 90'000.0);
    CHECK(pulse_ms < 95'000.0);
    const auto released = std::ranges::find_if(trace, [&](const std::string& line) {
        return line.find(kReleased) != std::string::npos && time_of(line) > pulse_ms;
    });
    REQUIRE(released != trace.end());
    CHECK(time_of(*released) == pulse_ms + 100.0);
    CHECK(calls_of_pulse(trace) == std::vector<std::string>{"gpio_set_level", "gpio_set_level", "uart_driver_delete",
                                                            "uart_param_config", "uart_set_pin", "uart_driver_install",
                                                            "uart_set_wakeup_threshold"});
    const std::vector<ot3::device_test::SentWord> words = ot3::device_test::words_to_boiler(trace);
    const auto next = std::ranges::find_if(words, [&](const auto& sent) { return sent.time_ms > pulse_ms; });
    REQUIRE(next != words.end());
    CHECK(next->time_ms < pulse_ms + 4'000.0);
}

TEST_CASE("switched on: no pulse as long as our own program is being replaced, then one 90 s after it") {
    std::string beginning(30'000, '\0');  // of a program: refused only when 33 KB are there
    beginning[0] = '\xE9';
    const auto prepare = [&](ot3::sim::Board& board) {
        board.disconnect_stm32();
        board.set_browser({.at_ms = 20'000,
                           .address = "/fw-upload",
                           .body = beginning,
                           .missing_bytes = 2'000'000,
                           .pause_ms = 500});  // 200 bytes a second, for 150 s
    };
    const Lines trace = ot3::device_test::run({.prepare = prepare, .program = app_with_pulse}, kFiveMinutesMs);
    REQUIRE(count(trace, kReset) == 1);
    CHECK(time_of_first(trace, kReset) > 170'000.0 + 90'000.0);
}

TEST_CASE("switched on for a boiler that is not heard: one pulse after 10 min of time-outs, for a silent chip none") {
    constexpr std::uint32_t kElevenMinutesMs = 660'000;
    const auto run = [](void (*prepare)(ot3::sim::Board&)) {
        const auto app_with_other_pulse = [] {
            ot3::app::run_application(
                {.screen = {}, .chip_restart = {.if_silent = false, .if_boiler_not_heard = true}});
        };
        return ot3::device_test::run({.prepare = prepare, .program = app_with_other_pulse}, kElevenMinutesMs);
    };
    const Lines trace = run([](ot3::sim::Board& board) { board.disconnect_boiler(); });
    REQUIRE(count(trace, kReset) == 1);
    CHECK(time_of_first(trace, kReset) > 600'000.0);
    CHECK(time_of_first(trace, kReset) < 605'000.0);
    CHECK(count(run(silent_stm32), kReset) == 0);
}

TEST_CASE("switched on: no pulse while the STM32 answers") {
    const Lines trace =
        ot3::device_test::run({.prepare = [](ot3::sim::Board&) {}, .program = app_with_pulse}, kFiveMinutesMs);
    CHECK(count(trace, kReset) == 0);
}

TEST_CASE("no pulse without both locks, and a refused one leaves everything as it was") {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    const ot3::sim::Board board(kernel);
    StmLink link({});
    bool finished = false;
    kernel.start_main([&] {
        link.start();
        const double start_ms = kernel.now_ms();
        {
            const auto use = link.lines().take();
            CHECK_FALSE(link.restart_program());
        }
        {
            const auto use = link.receiver().take();
            CHECK_FALSE(link.restart_program());
        }
        CHECK(count(trace.lines(), kReset) == 0);
        CHECK(kernel.now_ms() == start_ms);
        CHECK(link.restart_program());
        CHECK(kernel.now_ms() == start_ms + 650.0);
        CHECK(link.send(std::array<std::uint8_t, 2>{0xA0, 0x60}));
        CHECK_FALSE(link.is_in_boot_loader());
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(10'000);
    CHECK(finished);
    CHECK(count(trace.lines(), kReset) == 1);
    CHECK(count(trace.lines(), R"("esp_pm_lock_acquire", "name": "stm32-tx")") ==
          count(trace.lines(), R"("esp_pm_lock_release", "name": "stm32-tx")"));
}
