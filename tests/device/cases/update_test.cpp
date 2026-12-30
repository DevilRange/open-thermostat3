// The trial of a new version in the whole application (F08, section 5). The rules themselves are tested in core/, the
// slots in tests/update/; here is whether the parts of the application tell the truth and restart in time.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "cases/trace_lines.h"
#include "firmware_image.h"
#include "ot3/board/time.h"
#include "ot3/network/unit.h"
#include "ot3/update/update_lock.h"
#include "scenarios.h"
#include "sim/kernel.h"

namespace {

using ot3::device_test::between;
using ot3::device_test::count;
using ot3::device_test::line_with;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::device_test::time_of_first;
using ot3::sim::Board;
using ot3::sim::FlashFault;
using ot3::sim::Kernel;

constexpr const char* kLeft = "update: this version is left";
constexpr const char* kConfirmed = "esp_ota_mark_app_valid_cancel_rollback";
/// The web server has the connection of an upload again; without that it serves one browser less until a restart.
constexpr const char* kConnectionBack = "web_connection_back";

/// A file that 33 KB show to be no program and that comes with 20 KB a second.
Board::Browser file_without_program() {
    return {.at_ms = 20'000,
            .address = "/fw-upload",
            .body = std::string(400'000, '\0'),
            .missing_bytes = 1'000'000,
            .pause_ms = 5};
}

/// On the unit nothing runs after a restart. Here it ends only the task that asks for it, so later ones do not count.
bool has_restarted(const Lines& trace) {
    return count(trace, "esp_restart") > 0;
}

}  // namespace

TEST_CASE("a version that is not on trial is neither confirmed nor left") {
    const Lines trace = run_application([](Board& board) { board.disconnect_stm32(); }, 90'000);
    CHECK(count(trace, kLeft) == 0);
    CHECK(count(trace, kConfirmed) == 0);
    CHECK(count(trace, "esp_restart") == 0);
}

TEST_CASE("the task of the update lives only while it has something to do") {
    constexpr const char* kBegins = R"("xTaskCreatePinnedToCore", "name": "OTA")";
    constexpr const char* kEnds = R"("vTaskDelete", "name": "OTA")";
    const Lines settled = run_application([](Board& /*board*/) {}, 60'000);
    CHECK(count(settled, kBegins) == 0);

    const Lines on_trial = run_application([](Board& board) { board.set_new_version(); }, 60'000);
    CHECK(count(on_trial, kBegins) == 1);
    CHECK(count(on_trial, kEnds) == 0);

    for (const char* const address : {"/ota-seen", "/ota-state"}) {
        CAPTURE(address);
        const auto ask = [address](Board& board) {
            board.set_browser({.at_ms = 20'000, .address = address, .body = "{}"});
        };
        const Lines asked = run_application(ask, 60'000);
        CHECK(count(asked, kBegins) == 1);
        CHECK(count(asked, kEnds) == 1);
        const Lines asked_without_memory = run_application(
            [&](Board& board) {
                ask(board);
                board.refuse_task("OTA", 15'000, 40'000);
            },
            60'000);
        CHECK(count(asked_without_memory, kBegins) == 1);  // later
        CHECK(time_of_first(asked_without_memory, kBegins) >= 40'000);
        CHECK(count(asked_without_memory, kEnds) == 1);
    }
}

TEST_CASE("the page learns at its first question what is in the other slot") {
    const auto ask = [](Board& board) { board.set_browser({.at_ms = 20'000, .address = "/ota-state", .body = ""}); };
    CHECK(count(run_application(ask, 25'000), R"("previous":{"version":"before")") == 1);
    const Lines unknown = run_application(
        [&](Board& board) {
            ask(board);
            board.refuse_task("OTA");
        },
        25'000);
    CHECK(count(unknown, R"("previous":null,"looking":true)") == 1);
}

TEST_CASE("a file that comes right after the first look of the page is received, not refused for want of memory") {
    std::string beginning(1000, '\0');
    beginning[0] = '\xE9';
    const Lines trace = run_application(
        [&](Board& board) {
            board.set_browser({.at_ms = 20'000,
                               .address = "/fw-upload",
                               .body = beginning,
                               .missing_bytes = 2'000'000,
                               .asks_state_first = true});
        },
        40'000);
    CHECK(count(trace, "web_answer") == 2);
    CHECK(count(trace, R"("error":"memory")") == 0);
    CHECK(count(trace, R"("vTaskDelete", "name": "OTA")") ==
          count(trace, R"("xTaskCreatePinnedToCore", "name": "OTA")"));
}

TEST_CASE("the return after a trial looks for itself and does not rely on what the page was told") {
    const Lines trace = run_application(
        [](Board& board) {
            board.set_new_version();
            board.disconnect_stm32();
            board.set_browser({.at_ms = 20'000, .address = "/ota-state", .body = ""});
            board.damage_other_slot_at(30'000);
        },
        90'000);
    CHECK(count(trace, R"("previous":{"version":"before")") == 1);
    CHECK(count(trace, kLeft) == 1);  // tried
    CHECK(count(trace, "esp_restart") == 0);
    CHECK(count(trace, kConfirmed) == 1);  // better than none
}

TEST_CASE("while a file comes slowly the schedule changes the target, and it is saved") {
    // A point at every full hour, whatever the zone; the next one comes 40 s after the start. The stored target is 21.
    std::string day;
    for (int hour = 0; hour < 24; ++hour) {
        day += std::format(R"({}{{"t":"{:02}:00","v":{}}})", hour == 0 ? "" : ",", hour, hour % 2 == 0 ? 17 : 19);
    }
    std::string schedule = "{";
    for (const char* const name : {"mo", "tu", "we", "th", "fr", "sa", "su"}) {
        schedule += std::format(R"({}"{}":[{}])", schedule.size() == 1 ? "" : ",", name, day);
    }
    schedule += '}';
    constexpr std::int64_t kFullHour = 1'798'000'000 / 3600 * 3600;
    std::string beginning(12'000, '\0');  // of a program: refused only when 33 KB are there
    beginning[0] = '\xE9';
    const Lines trace = run_application(
        [&](Board& board) {
            board.set_clock(kFullHour - 40);
            auto& settings = board.flash_namespace("ot-thermostat");
            settings["scheduleEn"] = {.type = 'b', .content = {1}};
            settings["schedule"] = {.type = 's', .content = {schedule.c_str(), schedule.c_str() + schedule.size() + 1}};
            board.set_browser({.at_ms = 20'000,
                               .address = "/fw-upload",
                               .body = beginning,
                               .missing_bytes = 2'000'000,
                               .pause_ms = 500});  // 200 bytes a second, for 60 s
        },
        90'000);
    const Lines meanwhile = between(trace, 25'000, 75'000);
    CHECK(count(meanwhile, R"("key": "roomSp")") == 1);
    constexpr const char* kEnds = R"("vTaskDelete", "name": "OTA")";
    REQUIRE(count(trace, kEnds) == 1);
    CHECK(time_of_first(trace, kEnds) > 80'000);
    CHECK(time_of_first(trace, kEnds) < 83'000);
}

TEST_CASE("a file is refused early and still comes for ten seconds: nothing else is held up by it") {
    using ot3::update::LockHolder;
    constexpr const char* kHeld = "the update lock is held";
    const Lines trace = run_application(
        [&](Board& board) {
            board.set_browser(file_without_program());
            board.set_visitor([](ot3::network::Unit& unit) {
                if (unit.update_lock().holder() != LockHolder::Nobody) {
                    Kernel::current().record(kHeld);
                }
            });
        },
        40'000);
    CHECK(count(between(trace, 20'000, 23'000), kHeld) > 0);
    CHECK(count(trace, kHeld) == count(between(trace, 20'000, 23'000), kHeld));
    const double end_ms = time_of_first(trace, R"("vTaskDelete", "name": "OTA")");
    CHECK(end_ms > 31'000);  // so long the rest is read
    CHECK(end_ms < 34'000);
}

TEST_CASE("a refused file writes nothing into the flash storage, however it fails") {
    Board::Browser no_program = file_without_program();
    no_program.pause_ms = 0;
    Board::Browser broken_off = no_program;  // the connection ends after 12 KB of a program
    broken_off.body = std::string(12'000, '\0');
    broken_off.body[0] = '\xE9';
    Board::Browser whole = no_program;  // all of it comes, and it is none
    whole.body.resize(5'000);
    whole.missing_bytes = 0;
    Board::Browser too_large = whole;
    too_large.missing_bytes = 5'000'000;
    ot3::test::File file = ot3::test::make_image();
    file[file.size() / 2] ^= 1;  // shows only at the very end
    Board::Browser damaged = whole;
    damaged.body = std::string(file.begin(), file.end());
    for (const Board::Browser& browser : {no_program, broken_off, whole, too_large, damaged}) {
        const Lines trace = run_application([&](Board& board) { board.set_browser(browser); }, 45'000);
        CAPTURE(line_with(trace, "web_answer"));
        CHECK(count(trace, R"("error":)") == 1);
        CHECK(count(trace, kConnectionBack) == 1);
        CHECK(count(between(trace, 20'000, 45'000), "nvs_") == 0);
    }
}

TEST_CASE("a good file is installed only if the storage can keep what the new version needs to know") {
    const ot3::test::File file = ot3::test::make_image();
    const auto upload = [&file](FlashFault fault) {
        return run_application(
            [&](Board& board) {
                board.set_browser(
                    {.at_ms = 20'000, .address = "/fw-upload", .body = std::string(file.begin(), file.end())});
                board.kernel().at(19'000, [&board, fault] { board.break_flash(fault); });
            },
            60'000);
    };
    constexpr const char* kTest = R"("key": "test")";
    const Lines good = upload(FlashFault::None);
    CAPTURE(line_with(good, "web_answer"));
    CHECK(count(good, R"("ok":true)") == 1);
    CHECK(count(good, kTest) == 1);
    CHECK(count(good, kConnectionBack) == 1);
    CHECK(count(good, "update: the other version is chosen") == 1);

    const Lines broken = upload(FlashFault::OwnArea);
    CAPTURE(line_with(broken, "web_answer"));
    CHECK(count(broken, R"("error":"storage")") == 1);
    CHECK(count(broken, kConnectionBack) == 1);
    CHECK(count(broken, "update: begin") == 0);
    CHECK(count(broken, "update: the other version is chosen") == 0);
}

TEST_CASE("a restart that is wanted while the rest of a refused file is read comes right after it") {
    const Lines trace = run_application(
        [&](Board& board) {
            board.set_browser(file_without_program());
            board.set_visitor([is_asked = false](ot3::network::Unit& unit) mutable {
                if (!is_asked && ot3::board::now_ms() > 25'000) {
                    is_asked = unit.in_main_loop([](ot3::network::MainLoop& main) { main.restart(0); });
                }
            });
        },
        60'000);
    REQUIRE(count(trace, "esp_restart") == 1);
    CHECK(time_of_first(trace, "esp_restart") > 31'000);
    CHECK(time_of_first(trace, "esp_restart") < 35'000);
}

TEST_CASE("a room sensor that is late after an update is told, one whose first value may still come is not") {
    constexpr std::size_t kTexts = 1 + 32 + 32;
    constexpr std::size_t kBuild = 32;
    ot3::sim::Bytes record(kTexts, 0);
    record[0] = 1;
    record.insert(record.end(), kBuild, 1);  // the simulated version, see sim/idf_update.cpp
    record.insert(record.end(), {1, 1, 0, 0, 0, std::uint8_t{2} | std::uint8_t{8}});  // confirmed; the room is lost
    const auto answer_at = [&record](double at_ms) {
        return run_application(
            [&](Board& board) {
                board.flash_namespace("nvs1/ot3-update")["last"] = {.type = 'x', .content = record};
                board.flash_namespace("ot-thermostat")["tempSource"] = {.type = 'i',
                                                                        .content = {1, 0, 0, 0}};  // pushed
                board.set_browser({.at_ms = at_ms, .address = "/ota-state", .body = ""});
            },
            static_cast<std::uint32_t>(at_ms) + 5000);
    };
    constexpr double kMinute = 60'000;
    const Lines waiting = answer_at(14 * kMinute);
    CAPTURE(line_with(waiting, "web_answer"));
    CHECK(count(waiting, R"("result":"confirmed","reason":"","seen":false})") == 1);
    const Lines late = answer_at(17 * kMinute);
    CHECK(count(late, R"("seen":false,"lost":["room"]})") == 1);
}

TEST_CASE("without memory for the task of the update a wanted restart works") {
    const Lines trace = run_application(
        [](Board& board) {
            board.refuse_task("OTA");
            board.console().typed = "reboot\n";
        },
        20'000);
    CHECK(has_restarted(trace));
    CHECK(time_of_first(trace, "esp_restart") < 15'000);
}

TEST_CASE("the start is watched before it waits for anything, so a new version that hangs in it is restarted") {
    const Lines trace = run_application([](Board& /*board*/) {}, 1'000);
    const auto line_of = [&trace](std::string_view text) {
        const auto found = std::ranges::find_if(
            trace, [text](const std::string& line) { return line.find(text) != std::string::npos; });
        REQUIRE(found != trace.end());
        return found - trace.begin();
    };
    const auto watched = line_of(R"("esp_task_wdt_add", "watched": "main")");
    CHECK(line_of("nvs_flash_init") < watched);
    // As the original sets it, only earlier
    CHECK(line_of(R"("esp_task_wdt_reconfigure", "timeout_ms": 30000, "idle_core_mask": 3, "trigger_panic": 1)") <
          watched);
    CHECK(watched < line_of("gpio_install_isr_service"));
    CHECK(watched < line_of("i2c_new_master_bus"));
}

TEST_CASE("a new version that gets no answer from the STM32 is left after a minute, and the unit restarts") {
    const Lines trace = run_application(
        [](Board& board) {
            board.set_new_version();
            board.disconnect_stm32();
        },
        90'000);
    CHECK(count(trace, kLeft) == 1);
    CHECK(count(trace, kConfirmed) == 0);
    const double left_ms = time_of_first(trace, kLeft);
    CHECK(left_ms > 60'000);
    CHECK(left_ms < 64'000);
    REQUIRE(has_restarted(trace));
    const double restarted_ms = time_of_first(trace, "esp_restart");
    CHECK(restarted_ms >= left_ms + 2500);
    CHECK(restarted_ms < left_ms + 4000);  // with the check of the other version
}

TEST_CASE("nothing is saved while the other version is checked, and what is due then is saved after it") {
    constexpr std::uint16_t kButtonsHeat = 172;
    long saved_after = 0;
    for (double touched_ms = 54'000; touched_ms < 63'000; touched_ms += 500) {
        CAPTURE(touched_ms);
        const Lines trace = run_application(
            [touched_ms](Board& board) {
                board.set_new_version();
                board.disconnect_stm32();
                // The dark display looks for a finger in every 7th pass only, as the original does (B133).
                const ot3::sim::Finger waking{
                    .from_ms = touched_ms - 2000, .to_ms = touched_ms - 1000, .x = 20, .y = 20};
                const ot3::sim::Finger pressing{
                    .from_ms = touched_ms, .to_ms = touched_ms + 300, .x = kButtonsHeat, .y = 386};
                board.connect_gt911(0x5D, {waking, pressing});
            },
            70'000);
        const auto place_of = [&trace](std::string_view text) {
            const auto found = std::ranges::find_if(
                trace, [text](const std::string& line) { return line.find(text) != std::string::npos; });
            REQUIRE(found != trace.end());
            return found;
        };
        const auto begin = place_of(kLeft);
        const auto end = place_of("update: the other version is checked");
        const auto restart = place_of("esp_restart");
        CHECK(count({begin, end}, "nvs_set") == 0);
        CHECK(count({end, trace.end()}, "nvs_set") == count({end, restart}, "nvs_set"));
        CHECK(count({trace.begin(), restart}, R"("key": "chMode")") == 1);
        saved_after += count({end, restart}, R"("key": "chMode")");
    }
    CHECK(saved_after > 0);
}

TEST_CASE("a new version that nobody can reach is left after ten minutes") {
    const Lines trace = run_application([](Board& board) { board.set_new_version(); }, 610'000);
    CHECK(count(trace, kLeft) == 1);
    const double left_ms = time_of_first(trace, kLeft);
    CHECK(left_ms > 600'000);
    CHECK(left_ms < 604'000);
    CHECK(has_restarted(trace));
}

TEST_CASE("a flash storage that does not work never makes the unit restart again and again") {
    for (const FlashFault fault :
         {FlashFault::Init, FlashFault::Open, FlashFault::Read, FlashFault::Write, FlashFault::OwnArea}) {
        CAPTURE(static_cast<int>(fault));
        const Lines settled = run_application([fault](Board& board) { board.break_flash(fault); }, 90'000);
        CHECK(count(settled, "esp_restart") == 0);
        CHECK(count(settled, kLeft) == 0);
        const Lines on_trial = run_application(
            [fault](Board& board) {
                board.set_new_version();
                board.break_flash(fault);
            },
            610'000);
        CHECK(count(on_trial, kConfirmed) == 0);
        CHECK(count(on_trial, kLeft) == 1);
        CHECK(has_restarted(on_trial));
        // Only settings that cannot be opened end the trial. In the other cases it ends because nobody can reach it.
        const bool is_open = fault != FlashFault::Init && fault != FlashFault::Open;
        CHECK((time_of_first(on_trial, kLeft) > 600'000) == is_open);
    }
}
