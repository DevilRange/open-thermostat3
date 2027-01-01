// The restart pulse for an STM32 that seems to hang (docs/features/F13, part 2). When it is due is tested in core/.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "cases/long_run.h"
#include "cases/trace_lines.h"
#include "ot3/app/application.h"
#include "ot3/board/stm_link.h"
#include "ot3/network/readings.h"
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

constexpr std::uint8_t kStatusId = 0;

/// What the page System reads, as a line of the trace.
void note_restarts(ot3::network::Unit& unit) {
    static_cast<void>(unit.in_main_loop([](ot3::network::MainLoop& main) {
        const auto readings = std::make_unique<ot3::network::Readings>();
        main.read(*readings);
        const ot3::network::ChipRestartReadings& told = readings->chip_restarts;
        const bool is_connected = readings->boiler.connection == ot3::link::Connection::Ok;
        ot3::sim::Kernel::current().record("chip", {{"silent", told.is_silent ? 1 : 0},
                                                    {"restarts", told.count},
                                                    {"ago", told.count > 0 ? told.last_s_ago : 0U},
                                                    {"connected", is_connected ? 1 : 0}});
    }));
}

/// The times of all pulses.
std::vector<double> pulses(const Lines& trace) {
    std::vector<double> times;
    for (const std::string& line : trace) {
        if (line.find(kReset) != std::string::npos) {
            times.push_back(time_of(line));
        }
    }
    return times;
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

TEST_CASE("switched off, as in the original: never a pulse, however long the STM32 is silent") {
    const auto app_without_pulse = [] { ot3::app::run_application({.screen = {}, .chip_restart = {}}); };
    const Lines trace = ot3::device_test::run({.prepare = silent_stm32, .program = app_without_pulse}, kFiveMinutesMs);
    CHECK(count(trace, kReset) == 0);
    CHECK(count(trace, "uart_driver_delete") == 0);
    CHECK(count(trace, "esp_restart") == 0);
}

TEST_CASE("at the start the lines get their levels before they become outputs, the start mode first: no low reset") {
    const Lines trace = ot3::device_test::run_application(silent_stm32, 10'000);
    std::vector<std::string> calls;
    for (const std::string& line : trace) {
        const bool is_level = line.find(R"("gpio_set_level", )") != std::string::npos;
        const bool is_direction = line.find(R"("gpio_set_direction", )") != std::string::npos;
        const bool is_ours =
            line.find(R"("gpio": 13,)") != std::string::npos || line.find(R"("gpio": 44,)") != std::string::npos;
        if ((is_level || is_direction) && is_ours) {
            calls.push_back(line.substr(line.find("\"gpio_set")));
        }
    }
    REQUIRE(calls.size() == 4);
    CHECK(calls[0].starts_with(R"("gpio_set_level", "gpio": 44, "level": 0)"));
    CHECK(calls[1].starts_with(R"("gpio_set_direction", "gpio": 44, "mode": "output")"));
    CHECK(calls[2].starts_with(R"("gpio_set_level", "gpio": 13, "level": 1)"));
    CHECK(calls[3].starts_with(R"("gpio_set_direction", "gpio": 13, "mode": "output_od")"));
}

TEST_CASE("one pulse after 90 s of silence, with the calls at the end of an update, then more words") {
    const Lines trace = ot3::device_test::run_application(silent_stm32, kFiveMinutesMs);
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

TEST_CASE("an STM32 that answers again only after its reset gets one each time, and the page tells it") {
    constexpr double kWorksMs = 900'000;  // 15 minutes after each start, the first one long before ours
    const auto prepare = [](ot3::sim::Board& board) {
        board.hang_stm32_after(kWorksMs);
        ot3::device_test::Visits visits;
        for (const double at_s : {60.0, 985.0, 1'000.0, 1'900.0, 1'990.0}) {
            visits.at(at_s * 1'000.0, note_restarts);
        }
        visits.add_to(board);
    };
    const Lines trace = ot3::device_test::run_application(prepare, 2'000'000);
    const std::vector<double> times = pulses(trace);
    REQUIRE(times.size() == 2);
    CHECK(times[0] > kWorksMs - 1'000.0 + 89'000.0);
    CHECK(times[0] < kWorksMs + 95'000.0);
    CHECK(times[1] - times[0] > kWorksMs + 89'000.0);
    CHECK(times[1] - times[0] < kWorksMs + 95'000.0);

    // Healthy, silent just before the pulse, healthy again, silent, healthy. The connection state knows nothing of it.
    const Lines told = ot3::device_test::between(trace, 0, 2'000'000);
    std::vector<std::string> notes;
    std::ranges::copy_if(told, std::back_inserter(notes),
                         [](const std::string& line) { return line.find(R"("chip", )") != std::string::npos; });
    REQUIRE(notes.size() == 5);
    CHECK(notes[0].find(R"("silent": 0, "restarts": 0, "ago": 0, "connected": 1)") != std::string::npos);
    CHECK(notes[1].find(R"("silent": 0, "restarts": 0, "ago": 0, "connected": 0)") != std::string::npos);
    CHECK(notes[2].find(R"("silent": 0, "restarts": 1,)") != std::string::npos);
    CHECK(notes[2].find(R"("connected": 1)") != std::string::npos);
    CHECK(notes[3].find(R"("restarts": 1,)") != std::string::npos);
    CHECK(notes[4].find(R"("silent": 0, "restarts": 2,)") != std::string::npos);
}

TEST_CASE("no pulse while an update of the STM32 runs, then one 90 s after its end") {
    const auto prepare = [](ot3::sim::Board& board) {
        board.disconnect_stm32();
        ot3::device_test::Visits visits;
        visits.at(85'000, [](ot3::network::Unit& unit) {  // it fails after 11.8 s; without it a pulse is due at 91 s
            using ot3::update::LockHolder;
            CHECK(unit.update_lock().try_take(LockHolder::Stm32));  // as the web server does it
            CHECK(unit.update_stm32(ot3::device_test::stm32_program()) == ot3::network::StmUpdate::Failed);
            unit.update_lock().release(LockHolder::Stm32);
            ot3::sim::Kernel::current().record("end of update");
        });
        visits.add_to(board);
    };
    const Lines trace = ot3::device_test::run_application(prepare, kFiveMinutesMs);
    const double end_ms = time_of_first(trace, "end of update");
    CHECK(end_ms > 95'000.0);
    std::vector<double> afterwards;
    std::ranges::copy_if(pulses(trace), std::back_inserter(afterwards), [&](double time) { return time > end_ms; });
    REQUIRE(afterwards.size() == 1);
    CHECK(afterwards[0] > end_ms + 90'000.0);
    CHECK(afterwards[0] < end_ms + 95'000.0);
    CHECK(count(ot3::device_test::between(trace, 0, 85'000), kReset) == 0);
}

TEST_CASE("no pulse while our own task says nothing to the boiler: then the silence is ours") {
    const auto prepare = [](ot3::sim::Board& board) {
        board.disconnect_stm32();
        board.hang_task("OT");
    };
    const Lines trace = ot3::device_test::run_application(prepare, kFiveMinutesMs);
    CHECK(ot3::device_test::words_to_boiler(trace).empty());
    CHECK(count(trace, kReset) == 0);
}

TEST_CASE("far more unasked frames than the receive buffer holds: nothing hangs, nothing counts as an answer") {
    constexpr double kFromMs = 60'000;
    constexpr double kToMs = 62'000;
    constexpr double kBytesPerSecond = 9'400;  // almost half of what the line can carry
    const auto run = [](bool floods, bool answers) {
        return ot3::device_test::run_application(
            [=](ot3::sim::Board& board) {
                board.set_boiler_value(kStatusId, 0);
                if (!answers) {
                    board.disconnect_stm32();
                }
                if (floods) {
                    board.flood_from_stm32(kFromMs, kToMs, kBytesPerSecond);
                }
                ot3::device_test::Visits visits;
                visits.at(kToMs + 5'000, note_restarts);
                visits.add_to(board);
            },
            200'000);
    };
    const Lines healthy = run(true, true);
    CHECK(count(healthy, "esp_restart") == 0);
    CHECK(count(healthy, kReset) == 0);
    CHECK(count(healthy, R"("silent": 0, "restarts": 0, "ago": 0, "connected": 1)") == 1);
    const auto in_flood = ot3::device_test::words_to_boiler(ot3::device_test::between(healthy, kFromMs, kToMs));
    CHECK_FALSE(in_flood.empty());
    const auto later = ot3::device_test::words_to_boiler(ot3::device_test::between(healthy, kToMs, 200'000));
    CHECK(later.size() > 100);

    // Without an answer the pulse comes at the same time as without the flood.
    const Lines silent = run(true, false);
    REQUIRE(count(silent, kReset) == 1);
    CHECK(time_of_first(silent, kReset) == time_of_first(run(false, false), kReset));
    CHECK(count(silent, R"("connected": 0)") == 1);
}

TEST_CASE("no pulse as long as our own program is being replaced, then one 90 s after it") {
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
    const Lines trace = ot3::device_test::run_application(prepare, kFiveMinutesMs);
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

TEST_CASE("no pulse while the STM32 answers, with and without a boiler") {
    for (const bool has_boiler : {true, false}) {
        CAPTURE(has_boiler);
        const auto prepare = [&](ot3::sim::Board& board) {
            if (!has_boiler) {
                board.disconnect_boiler();
            }
        };
        CHECK(count(ot3::device_test::run_application(prepare, 1'200'000), kReset) == 0);
    }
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

TEST_CASE("200 pulses: each driver of the UART is given back before the next one, and every lock too") {
    constexpr long kPulses = 200;  // the memory itself is measured in the emulator: tests/device/emulator_pulses.py
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    const ot3::sim::Board board(kernel);
    StmLink link({});
    kernel.start_main([&] {
        link.start();
        for (long pulse = 0; pulse < kPulses; ++pulse) {
            CHECK(link.restart_program());
            CHECK(link.send(std::array<std::uint8_t, 2>{0xA0, 0x60}));
        }
        kernel.end_task();
    });
    kernel.run_until(200'000);
    CHECK(count(trace.lines(), kReset) == kPulses);
    CHECK(count(trace.lines(), R"("uart_driver_delete")") == kPulses);
    CHECK(count(trace.lines(), R"("uart_driver_install")") == kPulses + 1);
    CHECK(count(trace.lines(), R"("esp_pm_lock_acquire", "name": "stm32-tx")") ==
          count(trace.lines(), R"("esp_pm_lock_release", "name": "stm32-tx")"));
}
