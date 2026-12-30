// The schedule page of the whole application with played touches: from the stored schedule to the rows, and from a
// touch to the storage and the boiler. The rules in detail are in screen_schedule_test.cpp and tests/screen.
#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "cases/screen_texts.h"
#include "cases/trace_lines.h"
#include "ot3/network/unit.h"
#include "ot3/settings_requests.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::note_texts;
using ot3::device_test::run_application;
using ot3::device_test::shows;
using ot3::device_test::time_of_first;
using ot3::schedule::HoldMode;
using ot3::sim::Board;
using ot3::sim::Bytes;
using ot3::sim::Finger;
using ot3::sim::FlashFault;

constexpr double kTapMs = 200;

/// A place on the glass.
struct Place {
    std::uint16_t x;
    std::uint16_t y;
};
constexpr Place kMenu{436, 76};
constexpr Place kScheduleTile{350, 366};
constexpr Place kHeatingTile{130, 146};
constexpr Place kNextMenu{446, 256};
constexpr Place kInfoTile{130, 374};
constexpr Place kSwitch{320, 74};
constexpr Place kSecondDelete{416, 238};
constexpr Place kPlus{240, 437};
constexpr Place kAdd{131, 430};

Finger tap(double at_ms, Place place, double length_ms = kTapMs) {
    return {.from_ms = at_ms, .to_ms = at_ms + length_ms, .x = place.x, .y = place.y};
}

/// Opens the schedule page, which is there from second 22 on, and goes on with `taps`.
void open_schedule(Board& board, const std::string& schedule, std::vector<Finger> taps) {
    taps.insert(taps.begin(), {tap(20'000, kMenu), tap(21'000, kScheduleTile)});
    board.connect_aht20(19.0F);
    board.connect_gt911(0x5D, std::move(taps));
    auto& settings = board.flash_namespace("ot-thermostat");
    const auto text = [](std::string_view value) {
        Bytes content(value.begin(), value.end());
        content.push_back(0);
        return ot3::sim::FlashEntry{.type = 's', .content = content};
    };
    settings["schedule"] = text(schedule);
    settings["chMode"] = text("heat");
    settings["scheduleEn"] = {.type = 'b', .content = {1}};
}

/// As the web page does it, in the task of the web server.
void save_on_the_web(Board& board, double time_ms, const std::string& schedule) {
    board.kernel().at(time_ms, [&board, schedule] {
        board.kernel().create_task("httpd", 5, [&board, schedule] {
            const std::string body = R"({"skd":)" + schedule + "}";
            bool saved = false;
            const bool done = board.unit().in_main_loop([&](ot3::network::MainLoop& main) {
                saved = ot3::settings::save_schedule(main.settings(), body, {}).refusal == ot3::settings::Refusal::None;
            });
            board.kernel().record("saved_on_the_web", {{"worked", done && saved ? 1 : 0}});
            board.kernel().end_task();
        });
    });
}

/// The same for something else.
void on_the_web(Board& board, double time_ms, const std::function<void(ot3::network::MainLoop&)>& job) {
    board.kernel().at(time_ms, [&board, job] {
        board.kernel().create_task("httpd", 5, [&board, job] {
            CHECK(board.unit().in_main_loop(job));
            board.kernel().end_task();
        });
    });
}

std::string stored(const std::string& schedule) {
    return R"("nvs_set_str", "key": "schedule", "value": ")" + schedule + '"';
}

/// The last word with data ID 0 before this time: does the thermostat ask for heating?
bool asks_for_heating(const Lines& trace, double before_ms) {
    constexpr std::uint32_t kHeatingBit = 0x0100;
    bool asks = false;
    for (const ot3::device_test::SentWord& sent : ot3::device_test::words_to_boiler(trace)) {
        if (sent.time_ms < before_ms && ((sent.word >> 16U) & 0xFFU) == 0) {
            asks = (sent.word & kHeatingBit) != 0;
        }
    }
    return asks;
}

const std::string kTwoPoints = R"({"mo":[{"t":"06:00","v":21.5},{"t":"22:30","v":16}]})";
const std::string kRowsOfTwo = "[06:00][21.5 \u00b0C][22:30][16 \u00b0C]";

}  // namespace

TEST_CASE("the page shows the stored schedule, and a deleted point is gone from the page and from the storage") {
    const Lines trace = run_application(
        [](Board& board) {
            open_schedule(board, kTwoPoints, {tap(24'000, kSecondDelete)});
            note_texts(board, "opened", 23'000);
            note_texts(board, "deleted", 24'500);
        },
        32'000);
    CHECK(shows(trace, "opened", kRowsOfTwo));
    CHECK(shows(trace, "deleted", "[06:00][21.5 \u00b0C]"));
    CHECK_FALSE(shows(trace, "deleted", "22:30"));
    const std::string left = stored(R"({"mo":[{"t":"06:00","v":21.5}]})");
    CHECK(count(trace, left) == 1);
    CHECK(count(trace, R"("key": "schedule")") == 1);
    CHECK(time_of_first(trace, left) > 29'000);
}

// The plan looks every 20 s, so it takes the point over up to 20 s after the touch, as one from the web page.
TEST_CASE("an added point is shown, stored and used by the control") {
    const Lines trace = run_application(
        [](Board& board) {
            // The setpoint is 21, the form begins with 5.0 degrees on Monday at 00:00: in force until next Monday.
            open_schedule(board, "{}", {tap(24'000, kPlus), tap(26'000, kAdd)});
            note_texts(board, "form", 25'000);
            note_texts(board, "added", 26'500);
        },
        60'000);
    CHECK(shows(trace, "form", "[5.0\u00b0C]"));
    CHECK_FALSE(shows(trace, "added", "[5.0\u00b0C]"));
    CHECK(shows(trace, "added", "[00:00][5 \u00b0C]"));
    CHECK(count(trace, stored(R"({"mo":[{"t":"00:00","v":5}],"tu":[],"we":[],"th":[],"fr":[],"sa":[],"su":[]})")) == 1);
    CHECK(asks_for_heating(trace, 26'000));
    CHECK_FALSE(asks_for_heating(trace, 50'000));
    CHECK(count(trace, R"("nvs_set_blob", "key": "roomSp", "value": "0000a040")") == 1);
}

TEST_CASE("the schedule changes on the web while a finger is on a delete button: no point goes") {
    const std::string from_the_web = R"({"mo":[{"t":"22:30","v":16},{"t":"23:00","v":15}]})";
    const Lines trace = run_application(
        [&](Board& board) {
            open_schedule(board, kTwoPoints, {tap(24'000, kSecondDelete, 1'000), tap(35'000, kSecondDelete)});
            save_on_the_web(board, 24'500, from_the_web);
            note_texts(board, "after", 26'000);
        },
        45'000);
    CHECK(count(trace, R"("saved_on_the_web", "worked": 1)") == 1);
    CHECK(shows(trace, "after", "[22:30][16 \u00b0C][23:00][15 \u00b0C]"));
    CHECK(count(trace, stored(from_the_web)) == 1);
    // The next tap takes what is in that row now.
    CHECK(count(trace, stored(R"({"mo":[{"t":"22:30","v":16}]})")) == 1);
    CHECK(count(trace, R"("key": "schedule")") == 2);
}

TEST_CASE("the schedule changes on the web while the form is open: the point is added to the new one") {
    const Lines trace = run_application(
        [&](Board& board) {
            open_schedule(board, kTwoPoints, {tap(24'000, kPlus), tap(26'000, kAdd)});
            save_on_the_web(board, 25'000, R"({"mo":[{"t":"07:00","v":20}]})");
            note_texts(board, "added", 26'500);
        },
        32'000);
    CHECK(shows(trace, "added", "[00:00][5 \u00b0C][07:00][20 \u00b0C]"));
    CHECK_FALSE(shows(trace, "added", "22:30"));
    CHECK(count(trace, R"("value": "{"mo":[{"t":"00:00","v":5},{"t":"07:00","v":20}],"tu":[])") == 1);
}

TEST_CASE("a save that fails: the change is in use, and the status line tells it (B165)") {
    const auto status = [](bool works) {
        return run_application(
            [=](Board& board) {
                open_schedule(board, kTwoPoints,
                              {tap(24'000, kSecondDelete), tap(32'000, kMenu), tap(33'000, kHeatingTile)});
                if (!works) {
                    board.kernel().at(23'000, [&board] { board.break_flash(FlashFault::Write); });
                }
                note_texts(board, "page", 31'000);
                note_texts(board, "heating", 34'500);
            },
            35'000);
    };
    const Lines failed = status(false);
    CHECK(count(failed, R"("key": "schedule")") == 0);
    CHECK_FALSE(shows(failed, "page", "22:30"));
    CHECK(shows(failed, "heating", "[Storage error]"));
    CHECK_FALSE(shows(status(true), "heating", "[Storage error]"));
}

TEST_CASE("the thermostat's own screen tells that the storage refuses a target or a hold, until both are stored") {
    using ot3::network::MainLoop;
    const auto hold = [](HoldMode mode) {
        return [mode](MainLoop& main) {
            CHECK(main.hold({.mode = mode, .temperature_c = {}, .minutes = 60}) == ot3::settings::Refusal::None);
        };
    };
    const Lines trace = run_application(
        [&](Board& board) {
            board.connect_aht20(19.0F);
            const auto flash = [&board](double time_ms, FlashFault fault) {
                board.kernel().at(time_ms, [&board, fault] { board.break_flash(fault); });
            };
            flash(20'000, FlashFault::Write);
            on_the_web(board, 21'000, [](MainLoop& main) { main.set_room_setpoint(18.5F); });
            note_texts(board, "a target", 29'000);
            on_the_web(board, 30'000, hold(HoldMode::Boost));
            note_texts(board, "and a hold", 32'000);
            flash(33'000, FlashFault::None);
            on_the_web(board, 34'000, hold(HoldMode::Off));
            note_texts(board, "stored", 42'000);
            flash(43'000, FlashFault::Write);
            on_the_web(board, 44'000, hold(HoldMode::Boost));
            note_texts(board, "only a hold", 46'000);
        },
        47'000);
    CHECK(shows(trace, "a target", "[Storage error]"));
    CHECK(shows(trace, "and a hold", "[Storage error]"));
    CHECK_FALSE(shows(trace, "stored", "[Storage error]"));
    CHECK(shows(trace, "only a hold", "[Storage error]"));
}

TEST_CASE("a schedule without room for one more point: nothing is stored, and the form stays (B22)") {
    std::string full = R"({"mo":[{"t":"06:00","v":21})";
    while (full.size() < 3'970) {
        full += R"(,{"t":"06:00","v":21})";
    }
    full += "]}";
    const Lines trace = run_application(
        [&](Board& board) {
            open_schedule(board, full, {tap(24'000, kPlus), tap(26'000, kAdd)});
            note_texts(board, "after", 27'000);
        },
        33'000);
    CHECK(shows(trace, "after", "[5.0\u00b0C]"));
    CHECK(count(trace, R"("key": "schedule")") == 0);
}

TEST_CASE("the switch is stored; the points stay on the page") {
    const Lines trace = run_application(
        [](Board& board) {
            open_schedule(board, kTwoPoints, {tap(24'000, kSwitch)});
            note_texts(board, "off", 25'000);
        },
        31'000);
    CHECK(count(trace, R"("nvs_set_u8", "key": "scheduleEn", "value": 0)") == 1);
    CHECK(shows(trace, "off", kRowsOfTwo));
    CHECK(count(trace, R"("key": "schedule")") == 0);
}

TEST_CASE("the info page shows the next point") {
    // The clock is that of this computer: every day at the same time, so that the day alone is open.
    std::string every_day = "{";
    for (const char* day : {"mo", "tu", "we", "th", "fr", "sa", "su"}) {
        every_day += (every_day.size() > 1 ? ",\"" : "\"") + std::string(day) + R"(":[{"t":"12:00","v":19}])";
    }
    every_day += '}';
    const Lines trace = run_application(
        [&](Board& board) {
            open_schedule(board, every_day, {tap(22'500, kMenu), tap(23'500, kNextMenu), tap(24'500, kInfoTile)});
            note_texts(board, "info", 48'000);
        },
        49'000);
    CHECK(shows(trace, "info", "Schedule: Enabled/Setpoint: 19.0\u00b0 on "));
    CHECK(shows(trace, "info", ", 12:00]"));
}
