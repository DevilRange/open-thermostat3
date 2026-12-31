// What a finger does while the display is dark or darker than usual.
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "cases/trace_lines.h"
#include "ot3/app/application.h"
#include "scenarios.h"

extern "C" void app_main();  // the program of the device, with its defaults

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::sim::Board;
using ot3::sim::Finger;

constexpr std::uint8_t kGt911 = 0x5D;

Finger tap(double from_ms, std::uint16_t x, std::uint16_t y) {
    constexpr double kTapMs = 300;
    return {.from_ms = from_ms, .to_ms = from_ms + kTapMs, .x = x, .y = y};
}

void run_as_the_original() {
    ot3::app::run_application({.screen = {.waking_touch_presses_nothing = false}});
}

/// A new unit that has been dark since 60 s; the heating is off. The finger comes to the button "Heat".
long modes_stored_after(void (*program)(), const std::vector<double>& taps_ms) {
    const auto prepare = [&](Board& board) {
        board.connect_aht20();
        std::vector<Finger> fingers;
        for (const double from_ms : taps_ms) {
            fingers.push_back(tap(from_ms, 172, 386));
        }
        board.connect_gt911(kGt911, fingers);
    };
    const Lines trace = ot3::device_test::run({prepare, program}, 75'000);
    CHECK(count(trace, R"("panel_command", "cmd": "29")") == 2);  // start and wake
    return count(trace, R"("key": "chMode")");
}

}  // namespace

TEST_CASE("the touch that wakes the dark display does not press the button under it, the next one does (B58)") {
    CHECK(modes_stored_after(app_main, {65'000}) == 0);
    CHECK(modes_stored_after(app_main, {65'000, 66'000}) == 1);
    CHECK(modes_stored_after(run_as_the_original, {65'000}) == 1);
}

TEST_CASE("a second tap on a reset button counts only if the display has stayed bright (decision 82)") {
    // Longer than the 7 passes after which a dimmed display looks for a finger.
    constexpr double kTouchMs = 700;
    constexpr std::uint8_t kDimAfterS = 3;
    constexpr double kFirstMs = 14'000;
    const auto touch = [](double from_ms, std::uint16_t x, std::uint16_t y) {
        return Finger{.from_ms = from_ms, .to_ms = from_ms + kTouchMs, .x = x, .y = y};
    };
    const auto restarts = [&](double second_ms) {
        const Lines trace = ot3::device_test::run_application(
            [&](Board& board) {
                board.connect_aht20();
                board.flash_namespace("ot-thermostat")["DispDimTout"] = {.type = 'b', .content = {kDimAfterS}};
                board.connect_gt911(kGt911, {touch(8'000, 436, 76), touch(10'000, 446, 256), touch(12'000, 350, 366),
                                             touch(kFirstMs, 100, 207), touch(second_ms, 100, 207)});
            },
            25'000);
        return count(trace, "esp_restart");
    };
    CHECK(restarts(kFirstMs + 2'000) == 1);
    CHECK(restarts(kFirstMs + 4'300) == 0);  // it would still be within the 5 s
}

TEST_CASE("the display follows the finger on \"Dim brightness\" in every pass, though it is darker then (B133)") {
    constexpr std::uint16_t kDimmedSliderY = 287;
    constexpr double kStartMs = 12'000;
    constexpr double kStepMs = 100;
    constexpr std::size_t kSteps = 20;
    constexpr double kEndMs = kStartMs + (kSteps * kStepMs);
    const Lines trace = ot3::device_test::run_application(
        [](Board& board) {
            board.connect_aht20();
            std::vector<Finger> fingers{tap(6'000, 436, 76), tap(8'000, 446, 256), tap(10'000, 350, 146)};
            for (std::size_t step = 0; step < kSteps; ++step) {
                const double from_ms = kStartMs + (static_cast<double>(step) * kStepMs);
                const auto x = static_cast<std::uint16_t>(100 + (10 * step));
                fingers.push_back({.from_ms = from_ms, .to_ms = from_ms + kStepMs, .x = x, .y = kDimmedSliderY});
            }
            board.connect_gt911(kGt911, fingers);
        },
        15'000);
    std::set<std::string> brightnesses;  // the duty is written in every pass
    for (const auto& line : trace) {
        const double time_ms = ot3::device_test::time_of(line);
        const std::size_t duty_at = line.find(R"("duty": )");
        if (time_ms >= kStartMs && time_ms < kEndMs && duty_at != std::string::npos) {
            brightnesses.insert(line.substr(duty_at));
        }
    }
    CHECK(brightnesses.size() >= kSteps - 2);
}
