// Why the unit has restarted, for the log and the page System (ours; the original tells nothing).
#include "restart_reason.h"

#include <doctest/doctest.h>

#include <string>

#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::sim::LastRun;

std::string reason_after(const LastRun& last_run) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    board.set_last_run(last_run);
    ot3::app::restart_reason::read(esp_reset_reason());
    return std::string(ot3::app::restart_reason::text());
}

}  // namespace

// The first case, because the text is only empty until there was a reason.
TEST_CASE("restart reason: nothing after power on or a wanted restart, else the cause with what the report says") {
    CHECK(reason_after({.reset_reason = ESP_RST_POWERON}).empty());
    CHECK(reason_after({.reset_reason = ESP_RST_SW, .last_words = "an old report"}).empty());

    const std::string words = "assert failed: multi_heap_free multi_heap_poisoning.c:279 (head != NULL)";
    CHECK(reason_after({.reset_reason = ESP_RST_PANIC, .last_words = words}) == "Crash: " + words);
    CHECK(reason_after({.reset_reason = ESP_RST_PANIC, .last_words = std::string(500, 'x')}) ==
          "Crash: " + std::string(192, 'x'));
    CHECK(reason_after({.reset_reason = ESP_RST_PANIC, .task = "httpd"}) == "Crash: task httpd at 0x42012345");
    CHECK(reason_after({.reset_reason = ESP_RST_PANIC, .task = "sixteen letters!"}) ==
          "Crash: task sixteen letters! at 0x42012345");
    CHECK(reason_after({.reset_reason = ESP_RST_PANIC}) == "Crash");
    CHECK(reason_after({.reset_reason = ESP_RST_PANIC, .last_words = words, .report_is_damaged = true}) == "Crash");
    CHECK(reason_after({.reset_reason = ESP_RST_PANIC, .task = "httpd", .report_is_damaged = true}) == "Crash");
    CHECK(reason_after({.reset_reason = ESP_RST_TASK_WDT, .task = "main"}) == "Watchdog: task main at 0x42012345");
    CHECK(reason_after({.reset_reason = ESP_RST_WDT, .last_words = "an old report", .rom_reason = 9}) ==
          "Watchdog: reset reason 9");
    CHECK(reason_after({.reset_reason = ESP_RST_WDT, .rom_reason = 16}) == "Watchdog: reset reason 16");
    CHECK(reason_after({.reset_reason = ESP_RST_BROWNOUT, .last_words = "an old report"}) == "Supply voltage too low");
}
