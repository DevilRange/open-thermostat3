// The WiFi page of the screen together with the network and the main loop: a new network whose storing fails
// (B167), and OK without a network (B170) or without a password that is needed (B171).
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "cases/trace_lines.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::device_test::time_of_first;
using ot3::sim::Board;

constexpr double kFirstOkMs = 30'000;
constexpr double kArrowMs = 37'000;
constexpr double kSecondOkMs = 40'000;

ot3::sim::Finger tap(double at_ms, std::uint16_t x, std::uint16_t y) {
    constexpr double kTapMs = 200;
    return {.from_ms = at_ms, .to_ms = at_ms + kTapMs, .x = x, .y = y};
}

/// Opens the WiFi page, where the search finds "Home", and taps OK twice; the arrow between them searches again.
/// The network "Router" is stored before.
void enter_home(Board& board) {
    board.connect_aht20();
    board.connect_gt911(0x5D, {tap(20'000, 436, 76), tap(22'000, 446, 256), tap(24'000, 130, 146),
                               tap(kFirstOkMs, 427, 438), tap(kArrowMs, 438, 160), tap(kSecondOkMs, 427, 438)});
    board.wifi().answers = true;
    board.wifi().router = "Home";
}

/// Notes what the page shows between title and list, where it says what is wrong: a number for the picture there.
void note_line(Board& board, const char* when, double time_ms) {
    board.kernel().at(time_ms, [&board, when] {
        constexpr std::size_t kTop = 98;
        constexpr std::size_t kRows = 38;
        const std::span<const std::uint8_t> picture(board.picture());
        const auto band = picture.subspan(kTop * Board::kPictureRowBytes, kRows * Board::kPictureRowBytes);
        const std::string bytes(band.begin(), band.end());
        board.kernel().record(when, {{"line", std::to_string(std::hash<std::string>{}(bytes))}});
    });
}

std::string noted_line(const Lines& trace, const std::string& when) {
    for (const std::string& line : trace) {
        if (line.find(when) != std::string::npos) {
            return line.substr(line.find("\"line\""));
        }
    }
    return {};
}

}  // namespace

TEST_CASE("a network that is stored: message for 3 s, then the restart") {
    const Lines trace = run_application(enter_home, 50'000);
    CHECK(count(trace, R"("wifi_store")") == 1);
    const double stored_ms = time_of_first(trace, R"("wifi_store")");
    const double restart_ms = time_of_first(trace, "esp_restart");
    CHECK(stored_ms > kFirstOkMs);
    CHECK(restart_ms > stored_ms + 3'000);
    CHECK(restart_ms < stored_ms + 3'500);
}

TEST_CASE("a network that cannot be stored: no restart, and the page says so; the second OK works") {
    const auto recovers = [](Board& board) {
        enter_home(board);
        board.wifi().stores = false;
        board.kernel().at(kSecondOkMs - 1'000, [&board] { board.wifi().stores = true; });
    };
    const Lines trace = run_application(recovers, 50'000);
    CHECK(count(trace, R"("name": "Home", "worked": 0)") > 0);
    CHECK(count(trace, R"("name": "Home", "worked": 1)") == 1);
    CHECK(count(trace, "esp_restart") == 1);
    CHECK(time_of_first(trace, "esp_restart") > kSecondOkMs + 3'000);
}

TEST_CASE("the unit goes on in the new network without a restart; after a loss of power it is in the old one") {
    const auto fails = [](Board& board) {
        enter_home(board);
        board.wifi().stores = false;
        note_line(board, "before_ok", kFirstOkMs - 1'000);
        note_line(board, "after_first_ok", kFirstOkMs + 5'000);
        note_line(board, "after_second_ok", kSecondOkMs + 5'000);
        board.kernel().at(49'000, [&board] {
            board.kernel().record(
                "at_the_end", {{"name", board.wifi().stored_name}, {"joined", board.wifi().is_connected() ? 1 : 0}});
        });
    };
    const Lines trace = run_application(fails, 50'000);
    CHECK(count(trace, "esp_restart") == 0);
    CHECK(count(trace, R"("at_the_end", "name": "Router", "joined": 1)") == 1);

    const std::string before = noted_line(trace, "before_ok");
    CHECK_FALSE(before.empty());
    CHECK(noted_line(trace, "after_first_ok") != before);
    CHECK(noted_line(trace, "after_second_ok") == noted_line(trace, "after_first_ok"));
}

TEST_CASE("OK before a network was found: the stored one stays and nothing restarts; the first name found is stored") {
    const auto finds_later = [](Board& board) {
        enter_home(board);
        board.wifi().router.clear();
        note_line(board, "before_ok", kFirstOkMs - 1'000);
        note_line(board, "after_first_ok", kFirstOkMs + 5'000);
        board.kernel().at(kArrowMs - 1'000, [&board] {
            board.kernel().record("in_between", {{"name", board.wifi().stored_name}});
            board.wifi().router = "Home";
        });
    };
    const Lines trace = run_application(finds_later, 50'000);
    CHECK(count(trace, R"("in_between", "name": "Router")") == 1);
    CHECK(noted_line(trace, "after_first_ok") != noted_line(trace, "before_ok"));
    CHECK(count(trace, R"("wifi_store")") == 1);
    CHECK(count(trace, R"("name": "Home", "worked": 1)") == 1);
    CHECK(count(trace, "esp_restart") == 1);
    CHECK(time_of_first(trace, "esp_restart") > kSecondOkMs + 3'000);
}

TEST_CASE("OK on a new unit before a network was found: nothing is stored and nothing restarts") {
    const auto finds_nothing = [](Board& board) {
        enter_home(board);
        board.wifi().stored_name.clear();
        board.wifi().router.clear();
        note_line(board, "before_ok", kFirstOkMs - 1'000);
        note_line(board, "after_first_ok", kFirstOkMs + 5'000);
        note_line(board, "after_second_ok", kSecondOkMs + 5'000);
    };
    const Lines trace = run_application(finds_nothing, 50'000);
    CHECK(count(trace, R"("wifi_store")") == 0);
    CHECK(count(trace, "esp_restart") == 0);
    const std::string before = noted_line(trace, "before_ok");
    CHECK_FALSE(before.empty());
    CHECK(noted_line(trace, "after_first_ok") != before);
    CHECK(noted_line(trace, "after_second_ok") == noted_line(trace, "after_first_ok"));
}

TEST_CASE("OK without a password: a network that needs one is not stored, and nothing restarts; an open one is") {
    const auto enters_nothing = [](Board& board) {
        enter_home(board);
        board.wifi().is_protected = true;
        note_line(board, "before_ok", kFirstOkMs - 1'000);
        note_line(board, "after_first_ok", kFirstOkMs + 5'000);
        board.kernel().at(kArrowMs - 1'000, [&board] {
            board.kernel().record("in_between", {{"name", board.wifi().stored_name}});
            board.wifi().is_protected = false;
        });
    };
    const Lines trace = run_application(enters_nothing, 50'000);
    CHECK(count(trace, R"("in_between", "name": "Router")") == 1);
    CHECK(noted_line(trace, "after_first_ok") != noted_line(trace, "before_ok"));
    CHECK(count(trace, R"("wifi_store")") == 1);
    CHECK(count(trace, R"("name": "Home", "worked": 1)") == 1);
    CHECK(time_of_first(trace, "esp_restart") > kSecondOkMs + 3'000);
}
