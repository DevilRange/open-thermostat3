// After five early crashes in a row the unit leaves out Bluetooth, MQTT and weather and heats with its own sensor
// (design decision 68). Which start is reduced, and for how long: tests/unit/update_crashes_test.cpp.
#include <doctest/doctest.h>
#include <esp_system.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "cases/crash_starts.h"
#include "cases/screen_texts.h"
#include "cases/trace_lines.h"
#include "cases/unit_bench.h"
#include "crash_memory.h"
#include "json_printer.h"
#include "ot3/board/time.h"
#include "ot3/network/network.h"
#include "scenarios.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "state_answers.h"

namespace {

using ot3::device_test::asks_for_heat;
using ot3::device_test::between;
using ot3::device_test::check_without_network;
using ot3::device_test::count;
using ot3::device_test::crash;
using ot3::device_test::heat_cold_room;
using ot3::device_test::Lines;
using ot3::device_test::note_texts;
using ot3::device_test::run_application;
using ot3::device_test::SentWord;
using ot3::device_test::set_heating;
using ot3::device_test::shows;
using ot3::device_test::start_before;
using ot3::device_test::time_of_first;
using ot3::device_test::wishes;
using ot3::device_test::words_to_boiler;
using ot3::sim::Board;

void note_waited_minutes(int minutes) {
    for (int i = 0; i < minutes; ++i) {
        ot3::update::early_crashes().note_waited_minute();
    }
}

/// Every different call once, without its time: a reduced start sets up the boiler before the network, so its passes
/// come a little earlier or later. Without the calls of the parts that it leaves out, and without the ones that bring
/// the drawn picture to the display, because there the screen tells of the reduced start.
std::set<std::string> calls_of_the_rest(const Lines& trace) {
    constexpr std::array<std::string_view, 8> kExpected{"nimble", "NimBLE",     "BTDM_INIT",       "BLE_INIT",
                                                        "\"ble_", "start_mqtt", "esp_cache_msync", "burner_code"};
    std::set<std::string> calls;
    for (const std::string& line : trace) {
        if (std::ranges::none_of(kExpected,
                                 [&](std::string_view part) { return line.find(part) != std::string::npos; })) {
            calls.insert(line.substr(line.find("\"task\"")));
        }
    }
    return calls;
}

/// What the page asks for, `after_ms` after a start with this reason.
std::string system_status(esp_reset_reason_t reason, std::uint32_t after_ms) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    board.set_last_run({.reset_reason = reason});
    board.damage_other_slot_at(0);  // no version to go back to
    std::string status;
    kernel.start_main([&] {
        const auto bench = std::make_unique<ot3::device_test::UnitBench>();
        bench->update.check_start();
        bench->start();
        ot3::board::wait_ms(after_ms);
        CHECK(bench->unit().in_main_loop([&](ot3::network::MainLoop& main) {
            ot3::network::Readings readings;
            main.read(readings);
            std::array<char, 4096> buffer{};
            ot3::network::JsonPrinter json(buffer);
            json.open_object();
            ot3::network::write_system_status(json, main.settings(), readings);
            json.close_object();
            REQUIRE(json.result().has_value());
            status = *json.result();
            std::erase_if(status, [](unsigned char character) { return std::isspace(character) != 0; });
        }));
        kernel.end_task();
    });
    constexpr std::uint32_t kLookAtOtherVersionMs = 1'000;  // at the fifth crash
    kernel.run_until(after_ms + (2 * kLookAtOtherVersionMs));
    return status;
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

constexpr std::uint8_t kBuiltIn = 0;
constexpr std::uint8_t kPushed = 1;
constexpr std::uint8_t kBluetooth = 2;

}  // namespace

TEST_CASE("reduced start: only after the fifth crash in a row, without the radio of Bluetooth and without MQTT") {
    for (const std::uint32_t crashes : {4U, 5U}) {
        CAPTURE(crashes);
        const bool is_reduced = crashes == 5;
        const Lines trace = run_application(
            [=](Board& board) {
                board.connect_aht20();
                crash(board, crashes);
            },
            20'000);
        CHECK(count(trace, "nimble_port_init") == (is_reduced ? 0 : 1));
        CHECK(count(trace, "start_mqtt") == (is_reduced ? 0 : 1));
        CHECK(count(trace, "esp_restart") == 0);
    }
}

TEST_CASE("reduced start: everything else works as always, no other call is missing or new") {
    const auto calls = [](const std::function<void(Board&)>& crashes) {
        return calls_of_the_rest(run_application(
            [=](Board& board) {
                heat_cold_room(board, kBuiltIn);
                board.connect_gt911(0x5D);
                crashes(board);
            },
            60'000));
    };
    const std::set<std::string> full = calls([](Board& board) { crash(board, 1); });
    // The start after the fifth crash also looks for a version to go back to. So this is a later one.
    const std::set<std::string> reduced = calls([](Board& board) {
        crash(board, 5);
        start_before(true);
        ot3::update::early_crashes().note_long_run();
    });
    constexpr std::size_t kDifferentCallsAtLeast = 200;
    CHECK(full.size() > kDifferentCallsAtLeast);
    std::vector<std::string> different;
    std::ranges::set_symmetric_difference(reduced, full, std::back_inserter(different));
    for (const std::string& call : different) {
        CAPTURE(call);
        CHECK(full.contains(call));
        CHECK(reduced.contains(call));
    }
}

TEST_CASE("reduced start: the boiler gets its words while the start of the network hangs, until the watchdog ends it") {
    constexpr std::uint32_t kWatchdogMs = 30'000;
    const auto start = [](std::uint32_t crashes) {
        return words_to_boiler(run_application(
            [=](Board& board) {
                heat_cold_room(board, kBuiltIn);
                crash(board, crashes);
                board.set_network_start(Board::NetworkStart::Hangs);
            },
            kWatchdogMs));
    };
    CHECK(start(4).empty());  // a full start keeps the order of the original
    double last_ms = 0;
    for (const SentWord& sent : start(5)) {
        CAPTURE(sent.time_ms);
        CHECK(sent.time_ms - last_ms < 3'000);
        last_ms = sent.time_ms;
    }
    CHECK(kWatchdogMs - last_ms < 3'000);
}

TEST_CASE("the screen says that parts are off after the crashes, and that Wi-Fi is one of them") {
    const auto line_after = [](std::uint32_t crashes, const std::string& line) {
        const Lines trace = run_application(
            [=](Board& board) {
                heat_cold_room(board, kBuiltIn);
                crash(board, crashes);
                note_texts(board, "heating", 20'000);
            },
            21'000);
        return shows(trace, "heating", line);
    };
    CHECK_FALSE(line_after(4, " after crashes]"));
    CHECK(line_after(5, "[Reduced after crashes]"));
    CHECK(line_after(6, "[No Wi-Fi after crashes]"));
}

TEST_CASE("second step: the network that hung or crashed is not started again, and the room is heated") {
    for (const auto network : {Board::NetworkStart::Hangs, Board::NetworkStart::Crashes}) {
        for (const std::uint8_t source : {kBuiltIn, kPushed, kBluetooth}) {
            CAPTURE(static_cast<int>(network));
            CAPTURE(source);
            const auto start = [=](std::uint32_t crashes) {
                return run_application(
                    [=](Board& board) {
                        heat_cold_room(board, source);
                        crash(board, crashes);
                        board.set_network_start(network);
                    },
                    60'000);
            };
            CHECK_FALSE(asks_for_heat(start(5)));  // nobody reads the room sensor while the main task stands
            const Lines second = start(6);
            check_without_network(second);
            CHECK(count(second, "esp_restart") == 0);
            REQUIRE(asks_for_heat(second));
            const double first_word_ms = words_to_boiler(second).front().time_ms;
            const double heating_ms = wishes(second, true).front().time_ms;
            CHECK(first_word_ms < 1'000);
            CHECK(heating_ms < 15'000);
            CHECK(std::ranges::none_of(wishes(second, false),
                                       [=](const SentWord& sent) { return sent.time_ms > heating_ms; }));
            MESSAGE("first word to the boiler after ", first_word_ms, " ms, heating after ", heating_ms, " ms");
        }
    }
}

TEST_CASE("second step: without the built-in sensor the owner's setting for a sensor failure counts") {
    for (const std::uint8_t source : {kBuiltIn, kPushed, kBluetooth}) {
        for (const bool heats : {false, true}) {
            CAPTURE(source);
            CAPTURE(heats);
            const Lines trace = run_application(
                [=](Board& board) {
                    set_heating(board, source, heats);
                    crash(board, 6);
                },
                5 * 60'000);
            CHECK(asks_for_heat(trace) == heats);
            CHECK(asks_for_heat(between(trace, 4 * 60'000, 5 * 60'000)) == heats);
        }
    }
}

TEST_CASE("second step: at the end of the wait everything starts again; if that fails, the same step goes on") {
    const auto start = [](std::uint32_t end_ms, const std::function<void(Board&)>& end_of_last_run) {
        return run_application(
            [=](Board& board) {
                heat_cold_room(board, kBuiltIn);
                crash(board, 6);
                start_before(true);
                note_waited_minutes(59);
                end_of_last_run(board);
            },
            end_ms);
    };
    const Lines last_minute = start(90'000, [](Board& /*board*/) {});
    check_without_network(last_minute);
    CHECK(time_of_first(last_minute, "esp_restart") == doctest::Approx(60'000).epsilon(0.02));

    const auto try_all = [](Board& board) {
        note_waited_minutes(1);
        ot3::update::early_crashes().note_try();
        board.set_last_run({.reset_reason = ESP_RST_SW});
    };
    const Lines full = start(20'000, try_all);
    for (const char* call : {"esp_netif_init", "nimble_port_init", "start_mqtt"}) {
        CAPTURE(call);
        CHECK(count(full, call) > 0);
    }

    const Lines after_failed_try = start(120'000, [=](Board& board) {
        try_all(board);
        start_before(false);
        board.set_last_run({.reset_reason = ESP_RST_TASK_WDT});
        board.set_network_start(Board::NetworkStart::Hangs);
    });
    check_without_network(after_failed_try);
    CHECK(asks_for_heat(after_failed_try));
    CHECK(count(after_failed_try, "esp_restart") == 0);  // now it waits for 6 hours
}

TEST_CASE("second step: a Wi-Fi network that is entered cannot be stored, and the screen says so") {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    const Board board(kernel);
    ot3::network::Network network;  // never started
    network.set_wifi("Router", "password");
    CHECK(network.status().keeping == ot3::network::Status::Keeping::Failed);
}

TEST_CASE(
    "second step: a reset on the screen with its second tap really forgets the stored Wi-Fi network, although its "
    "driver does not run") {
    struct Button {
        std::uint16_t y = 0;
        bool forgets = false;
    };
    constexpr std::array kButtons = {Button{.y = 141, .forgets = true},    // "WiFi and config"
                                     Button{.y = 207, .forgets = true},    // "WiFi"
                                     Button{.y = 273, .forgets = false}};  // "Config"
    for (const Button& button : kButtons) {
        CAPTURE(button.y);
        const Lines trace = run_application(
            [&](Board& board) {
                board.connect_gt911(0x5D,
                                    {{.from_ms = 10'000, .to_ms = 10'200, .x = 436, .y = 76},   // menu
                                     {.from_ms = 11'000, .to_ms = 11'200, .x = 446, .y = 256},  // its second page
                                     {.from_ms = 12'000, .to_ms = 12'200, .x = 350, .y = 366},  // "Reset Settings"
                                     {.from_ms = 13'000, .to_ms = 13'200, .x = 100, .y = button.y},
                                     {.from_ms = 15'000, .to_ms = 15'200, .x = 100, .y = button.y}});
                crash(board, 6);
            },
            30'000);
        check_without_network(trace);
        CHECK(count(trace, "forget_stored_network") == (button.forgets ? 1 : 0));
        CHECK(count(trace, "esp_restart") == 1);  // with everything, because the owner wants it
    }
}

TEST_CASE("reduced start: a changed setting does not bring the left-out sensor back") {
    const Lines trace = run_application(
        [](Board& board) {
            heat_cold_room(board, kPushed);
            board.connect_gt911(0x5D, {{.from_ms = 30'000, .to_ms = 30'200, .x = 278, .y = 440},
                                       {.from_ms = 30'600, .to_ms = 30'800, .x = 278, .y = 440}});
            crash(board, 5);
        },
        90'000);
    CHECK(count(between(trace, 30'000, 90'000), "nvs_commit") > 0);  // the finger has changed the target
    CHECK(asks_for_heat(between(trace, 60'000, 90'000)));
    CHECK(wishes(between(trace, 30'000, 90'000), false).empty());
}

TEST_CASE("reduced start: with a left-out sensor the built-in one measures, also if the owner has switched that off") {
    for (const std::uint8_t source : {kBluetooth, kPushed}) {
        CAPTURE(source);
        const auto run = [=](std::uint32_t crashes) {
            return run_application(
                [=](Board& board) {
                    heat_cold_room(board, source);
                    crash(board, crashes);
                },
                60'000);
        };
        CHECK(asks_for_heat(run(5)));
        CHECK_FALSE(asks_for_heat(run(4)));  // a full start waits for the chosen sensor
    }
}

TEST_CASE("the page: nothing in a normal start, the whole minutes left in a reduced one, nothing after the next try") {
    CHECK_FALSE(contains(system_status(ESP_RST_POWERON, 0), "reduced"));
    for (std::uint32_t crash = 1; crash < 5; ++crash) {
        CHECK_FALSE(contains(system_status(ESP_RST_PANIC, 0), "reduced"));
    }
    const std::string reduced = system_status(ESP_RST_PANIC, 90'000);
    CHECK(contains(reduced, R"("reducedStart":true,"reducedMin":59)"));
    ot3::update::early_crashes().note_try();  // right before the restart that tries everything
    CHECK_FALSE(contains(system_status(ESP_RST_SW, 0), "reduced"));
}
