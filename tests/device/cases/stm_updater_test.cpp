// A new program for the STM32, with a simulated boot loader. The calls are compared with the original's trace
// (scenario stm32-update).
#include "ot3/board/stm_updater.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "cases/trace_lines.h"
#include "scenarios.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::board::StmLink;
using ot3::board::StmUpdater;
using ot3::device_test::stm32_program;
using Bytes = std::vector<std::uint8_t>;

struct Result {
    std::optional<StmUpdater::Result> installed;
    std::uint32_t took_ms = 0;
    bool sends_afterwards = false;
    Bytes flash;
    std::vector<std::string> trace;
};

Result install(const Bytes& program, const std::function<void(ot3::sim::Board&)>& prepare,
               const StmLink::Corrections& corrections = {}) {
    Result result;
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    prepare(board);
    StmLink link(corrections);
    kernel.start_main([&] {
        link.start();
        const double start_ms = kernel.now_ms();
        result.installed = StmUpdater(link).install(program);
        result.took_ms = static_cast<std::uint32_t>(kernel.now_ms() - start_ms);
        result.sends_afterwards = link.send(Bytes{0xA0, 0x60});
        kernel.end_task();
    });
    kernel.run_until(60'000);
    result.flash = board.stm32_program();
    result.trace = trace.lines();
    return result;
}

}  // namespace

TEST_CASE("the STM32 gets the program, filled up with zeros to a whole block") {
    const Result result = install(stm32_program(), [](ot3::sim::Board&) {});
    REQUIRE(result.installed == StmUpdater::Result::Installed);
    CHECK(result.sends_afterwards);
    const Bytes program = stm32_program();
    CHECK(std::equal(program.begin(), program.end(), result.flash.begin()));
    CHECK(std::all_of(result.flash.begin() + 1000, result.flash.begin() + 1024, [](auto cell) { return cell == 0; }));
    CHECK(result.flash[1024] == 0xA5);  // the next page is untouched
}

TEST_CASE("a boot loader that does not answer: given up after 11.76 s, then normal traffic") {
    const Result result = install(stm32_program(), [](ot3::sim::Board& board) { board.disconnect_stm32(); });
    CHECK(result.installed == StmUpdater::Result::Failed);
    CHECK(result.took_ms == 11'760);
    CHECK(result.sends_afterwards);
}

TEST_CASE("the largest program fits, a larger one or none is refused at once") {
    const auto nothing = [](ot3::sim::Board&) {};
    CHECK(install(Bytes(StmUpdater::kMostBytes, 0x11), nothing).installed == StmUpdater::Result::Installed);
    CHECK(install(Bytes(StmUpdater::kMostBytes + 1, 0x11), nothing).took_ms == 0);
    CHECK(install({}, nothing).installed == StmUpdater::Result::WrongSize);
}

TEST_CASE("a boot loader with the short command for erasing: 256 pages at most, more are not even begun") {
    constexpr std::size_t kMost = 32'768;
    const auto short_erase = [](ot3::sim::Board& board) { board.set_short_erase(); };
    const Result fits = install(Bytes(kMost, 0x11), short_erase);
    CHECK(fits.installed == StmUpdater::Result::Installed);
    CHECK(fits.flash[kMost - 1] == 0x11);
    CHECK(fits.flash[kMost] == 0xA5);
    const Result too_large = install(Bytes(kMost + 1, 0x11), short_erase);
    CHECK(too_large.installed == StmUpdater::Result::Failed);
    CHECK(too_large.sends_afterwards);
    CHECK(std::ranges::all_of(too_large.flash, [](auto cell) { return cell == 0xA5; }));  // the old program
}

TEST_CASE("after an update, also a failed one, the STM32 can wake the unit through the UART as before (S11)") {
    for (const bool answers : {true, false}) {
        CAPTURE(answers);
        const Result result = install(stm32_program(), [&](ot3::sim::Board& board) {
            if (!answers) {
                board.disconnect_stm32();
            }
        });
        std::vector<std::string> calls;  // since the UART got its last driver
        for (const std::string& line : result.trace) {
            if (line.find("\"uart_driver_install\"") != std::string::npos) {
                calls.clear();
            }
            calls.push_back(line);
        }
        const auto place = [&](const std::string& text) {
            return std::ranges::find_if(calls, [&](const auto& line) { return line.find(text) != std::string::npos; });
        };
        const auto threshold = place(R"("uart_set_wakeup_threshold", "uart": 1, "edges": 3)");
        REQUIRE(threshold != calls.end());
        CHECK(threshold < place(R"("esp_pm_lock_release", "name": "stm32-tx")"));
        CHECK(place("gpio_wakeup_enable") == calls.end());
        CHECK(place("gpio_isr_handler_add") == calls.end());
    }
}

TEST_CASE("light sleep leaves the lines alone that start the STM32, also after an update and a failed one (F13)") {
    // The data lines, then start mode and reset
    constexpr std::array kPins{12, 11, 44, 13};
    for (const bool answers : {true, false}) {
        CAPTURE(answers);
        const auto prepare = [&](ot3::sim::Board& board) {
            if (!answers) {
                board.disconnect_stm32();
            }
        };
        const auto calls = [](const Result& result, int pin) {
            return ot3::device_test::count(result.trace,
                                           R"("gpio_sleep_sel_dis", "gpio": )" + std::to_string(pin) + "}");
        };
        const Result corrected = install(stm32_program(), prepare);
        const Result original = install(stm32_program(), prepare, {.control_lines_in_sleep = false});
        for (const int pin : kPins) {
            CAPTURE(pin);
            CHECK(calls(corrected, pin) == 4);  // twice at the start, for the boot loader, and after it
            CHECK(calls(original, pin) == (pin == 11 || pin == 12 ? 4 : 0));
        }
    }
}
