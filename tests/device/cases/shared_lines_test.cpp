// The commands of the panel and the UART of the STM32 share GPIO 11 and 12 (docs/design-decisions.md, 23). Whoever
// sends while the other one has them loses it, in the simulation too.
#include <doctest/doctest.h>
#include <driver/gpio.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "cases/trace_lines.h"
#include "ot3/board/i2c_bus.h"
#include "ot3/board/stm_link.h"
#include "ot3/board/stm_updater.h"
#include "ot3/board/time.h"
#include "ot3/display/display.h"
#include "ot3/stm_frame.h"
#include "ot3/stm_messages.h"
#include "ot3/stm_receiver.h"
#include "restart_request.h"
#include "scenarios.h"
#include "screen_part.h"
#include "sim/board.h"
#include "sim/kernel.h"

namespace {

using ot3::board::StmLink;
using ot3::board::StmUpdater;
using ot3::board::wait_ms;
using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::time_of;
using ot3::sim::Board;
using ot3::sim::Kernel;

constexpr std::uint32_t kQuestionEveryMs = 1'000;
constexpr ot3::display::LightSettings kSoonDark{
    .active_brightness = 255, .dimmed_brightness = 150, .dim_after_s = 1, .off_after_s = 2};
constexpr double kTouchMs = 5'000;
constexpr double kLongestPollMs = 500;  // a dark display looks for a finger every 490 ms

/// What happens in a run. The test sets it before the run, which is a copy of this process.
struct Plan {
    std::uint32_t first_question_ms = 500;
    std::optional<std::uint32_t> update_ms;
    std::optional<std::uint32_t> restart_ms;
};
Plan plan;

struct TaskMemory {
    static constexpr std::uint32_t kStackBytes = 6'144;
    std::array<StackType_t, kStackBytes> stack{};
    StaticTask_t task{};
};

void start_task(TaskFunction_t body, const char* name, UBaseType_t priority, StmLink& link, TaskMemory& memory) {
    xTaskCreateStaticPinnedToCore(body, name, TaskMemory::kStackBytes, &link, priority, memory.stack.data(),
                                  &memory.task, tskNO_AFFINITY);
}

[[noreturn]] void ask(void* argument) {
    auto& link = *static_cast<StmLink*>(argument);
    wait_ms(plan.first_question_ms);
    while (true) {
        const bool sent = link.ask_boiler(ot3::link::encode_opentherm_request(0).bytes());
        Kernel::current().record(sent ? "test_question" : "test_no_question");
        wait_ms(kQuestionEveryMs);
    }
}

void update(void* argument) {
    wait_ms(*plan.update_ms);
    Kernel::current().record("test_update_starts");
    const StmUpdater::Result result =
        StmUpdater(*static_cast<StmLink*>(argument)).install(ot3::device_test::stm32_program());
    const auto program = ot3::device_test::stm32_program();
    const bool complete = std::equal(program.begin(), program.end(), Board::current().stm32_program().begin());
    Kernel::current().record(result == StmUpdater::Result::Installed && complete ? "test_updated"
                                                                                 : "test_update_failed");
    vTaskDelete(nullptr);
}

void serve(StmLink& link, ot3::link::FrameReceiver& receiver) {
    std::array<std::uint8_t, 64> buffer{};
    for (const std::uint8_t byte : link.receive(buffer)) {
        const auto frame = receiver.push(byte);
        if (frame && ot3::link::decode_opentherm_answer(*frame)) {
            link.take_note_of_answer(true);
            Kernel::current().record("test_answer");
        }
    }
}

/// Display, link, the task that asks the boiler and the update, without the rest of the application.
void display_and_link() {
    static StmLink link({});
    static ot3::board::I2cBus bus;
    static ot3::settings::Settings settings;
    static ot3::app::RestartRequest restart;
    static ot3::network::Network network;
    static ot3::app::SettingsPart part(settings, {});
    static ot3::app::PlanPart schedule(settings, part.places(), {});
    static ot3::app::BluetoothPart bluetooth;
    static ot3::app::ScreenActions actions(part, schedule, network, bluetooth, restart);
    static std::array<lv_color_t, ot3::display::Display::kDrawPixels> pixels;
    static std::optional<ot3::screen::Screen> pages;
    static ot3::display::Display display(bus, link, actions, pixels, pages, {});
    static std::array<TaskMemory, 2> memory;
    static ot3::link::FrameReceiver receiver;
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ot3::display::Display::reset_panel();
    REQUIRE(display.start_hardware());
    display.start_pages({});
    if (plan.restart_ms) {
        restart.ask(0, *plan.restart_ms);
    }
    link.start();
    start_task(ask, "OT", 3, link, memory[0]);
    if (plan.update_ms) {
        start_task(update, "httpd", 5, link, memory[1]);
    }
    while (true) {
        serve(link, receiver);
        const bool lit = display.pass({}, kSoonDark);
        wait_ms(lit ? 1 : 20);
        wait_ms(50);
        if (restart.is_due(ot3::board::now_ms())) {
            if (const auto lines = ot3::app::RestartRequest::keep_updates_away(link)) {
                esp_restart();
            }
        }
    }
}

Lines run(const Plan& wanted, const ot3::device_test::Prepare& prepare, std::uint32_t end_ms = 12'000) {
    plan = wanted;
    return ot3::device_test::run({prepare, display_and_link}, end_ms);
}

ot3::device_test::Prepare touched_at(double from_ms, double boiler_delay_ms = 100) {
    return [=](Board& board) {
        board.connect_gt911(0x5D, {{.from_ms = from_ms, .to_ms = from_ms + kLongestPollMs, .x = 240, .y = 400}});
        board.set_boiler_delay_ms(boiler_delay_ms);
    };
}

const std::string kLastPanelCommand = R"("panel_command", "cmd": "29")";

/// What happened between the parts, for the message of a failed check.
std::string events(const Lines& trace) {
    std::string text;
    for (const std::string& line : trace) {
        const bool matters =
            line.find("\"test_") != std::string::npos || line.find(kLastPanelCommand) != std::string::npos;
        text += matters ? line + "\n" : "";
    }
    return text;
}

/// When the panel got its commands again; nothing if it did not wake.
std::optional<double> woken_at(const Lines& trace) {
    const auto start = std::ranges::find_if(
        trace, [](const std::string& line) { return line.find(kLastPanelCommand) != std::string::npos; });
    const auto wake = std::find_if(start + 1, trace.end(), [](const std::string& line) {
        return line.find(kLastPanelCommand) != std::string::npos;
    });
    return wake == trace.end() ? std::nullopt : std::optional(time_of(*wake));
}

}  // namespace

TEST_CASE("the link works after the start, however late the UART is set up") {
    for (std::uint32_t delay_ms = 0; delay_ms <= 400; delay_ms += 5) {
        CAPTURE(delay_ms);
        const Lines trace = ot3::device_test::run_application(
            [=](Board& board) {
                board.connect_aht20();
                board.connect_gt911(0x5D);
                board.set_start_delay_ms(delay_ms);
            },
            2'600);
        CHECK(count(trace, R"("uart_read_bytes", "uart": 1, "data": "a00005)") >= 1);
        CHECK(count(trace, kLastPanelCommand) == 1);
    }
}

TEST_CASE("a wake costs no question and no answer, wherever it falls") {
    for (const double boiler_delay_ms : {20.0, 100.0, 800.0}) {
        for (std::uint32_t shift_ms = 0; shift_ms < kQuestionEveryMs; shift_ms += 20) {
            CAPTURE(boiler_delay_ms);
            CAPTURE(shift_ms);
            const Lines trace = run({.first_question_ms = 500 + shift_ms, .update_ms = {}, .restart_ms = {}},
                                    touched_at(kTouchMs, boiler_delay_ms));
            CHECK(count(trace, "test_lost_answer") == 0);
            CHECK(count(trace, "test_no_question") == 0);
            CHECK(count(trace, "test_question") - count(trace, "test_answer") <= 1);  // the last one may be open
            const std::optional<double> woken = woken_at(trace);
            REQUIRE(woken.has_value());
            CHECK(*woken < kTouchMs + kLongestPollMs + 1'000 + 200);
        }
    }
}

TEST_CASE("without an answer of the boiler the display does not wait for one") {
    const auto silent = [](Board& board) {
        touched_at(kTouchMs)(board);
        board.disconnect_stm32();
    };
    for (std::uint32_t shift_ms = 0; shift_ms < kQuestionEveryMs; shift_ms += 50) {
        CAPTURE(shift_ms);
        const std::optional<double> woken =
            woken_at(run({.first_question_ms = 500 + shift_ms, .update_ms = {}, .restart_ms = {}}, silent));
        REQUIRE(woken.has_value());
        CHECK(*woken < kTouchMs + kLongestPollMs + 121);
    }
}

TEST_CASE("a touch at any moment of an update neither harms it nor wakes the display later") {
    constexpr std::uint32_t kUpdateMs = 5'000;
    for (std::uint32_t touch_ms = 4'400; touch_ms < 9'000; touch_ms += 50) {
        CAPTURE(touch_ms);
        const Lines trace = run({.update_ms = kUpdateMs, .restart_ms = {}}, touched_at(touch_ms), 16'000);
        INFO(events(trace));
        CHECK(count(trace, "test_updated") == 1);
        CHECK(count(trace, "test_lost_answer") == 0);
        const double start_ms = ot3::device_test::time_of_first(trace, "test_update_starts");
        const double end_ms = ot3::device_test::time_of_first(trace, "test_updated");
        const std::optional<double> woken = woken_at(trace);
        if (woken.has_value()) {
            CHECK((*woken < start_ms + 200 || *woken > end_ms));
        }
        if (touch_ms > start_ms + 200 && touch_ms + kLongestPollMs < end_ms) {
            CHECK_FALSE(woken.has_value());
        }
    }
}

TEST_CASE("an update that is asked for during a wake waits for its end") {
    constexpr double kWakeMs = 121;
    int during_the_wake = 0;
    for (std::uint32_t update_ms = 4'500; update_ms < 5'500; update_ms += 10) {
        CAPTURE(update_ms);
        const Lines trace = run({.update_ms = update_ms, .restart_ms = {}}, touched_at(kTouchMs));
        INFO(events(trace));
        CHECK(count(trace, "test_updated") == 1);
        const double start_ms = ot3::device_test::time_of_first(trace, "test_update_starts");
        const std::optional<double> woken = woken_at(trace);
        during_the_wake += woken.has_value() && start_ms < *woken && start_ms > *woken - kWakeMs ? 1 : 0;
    }
    CHECK(during_the_wake > 5);
}

TEST_CASE("a restart that is asked for during an update waits for its end") {
    int during_the_update = 0;
    for (std::uint32_t restart_ms = 5'000; restart_ms < 9'000; restart_ms += 100) {
        CAPTURE(restart_ms);
        const Lines trace = run({.update_ms = 5'000, .restart_ms = restart_ms}, touched_at(60'000), 20'000);
        INFO(events(trace));
        REQUIRE(count(trace, "esp_restart") == 1);
        const double start_ms = ot3::device_test::time_of_first(trace, "test_update_starts");
        const double end_ms = ot3::device_test::time_of_first(trace, "test_updated");
        const double restarted_ms = ot3::device_test::time_of_first(trace, "esp_restart");
        CHECK((restarted_ms <= start_ms || restarted_ms >= end_ms));
        during_the_update += restart_ms > start_ms && restart_ms < end_ms ? 1 : 0;
    }
    CHECK(during_the_update > 15);
}

TEST_CASE("the STM32 wakes the unit by the low level, the interrupt comes with the falling edge: set in this order") {
    const Lines trace = ot3::device_test::run_application([](Board& board) { board.connect_aht20(); }, 1'000);
    const auto place = [&](const std::string& text) {
        const auto found =
            std::ranges::find_if(trace, [&](const std::string& line) { return line.find(text) != std::string::npos; });
        REQUIRE(found != trace.end());
        return found - trace.begin();
    };
    CHECK(place(R"("gpio_wakeup_enable", "gpio": 11)") < place(R"("gpio_set_intr_type", "gpio": 11)"));
    CHECK(count(trace, R"("gpio_set_intr_type", "gpio": 11)") == 1);
}
