// A network name with the most bytes there can be, 32, has no zero behind it in the driver. In the tile, on the page,
// in the console's list and where it is stored again the name stands whole and with nothing behind it, and the password
// nowhere. How the driver's bytes become the name: tests/network/wifi_radio_test.cpp. Not here: the answers of the web
// server, which this simulation does not have. And a password that is typed on the screen is only stored.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "cases/screen_texts.h"
#include "cases/trace_lines.h"
#include "printed_text.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::note_texts;
using ot3::device_test::run_application;
using ot3::device_test::shows;
using ot3::sim::Board;
using ot3::test::PrintedText;

const std::string kPassword = "Xq7 the password of the network";
const std::string kTyped = "sssss";

ot3::sim::Finger tap(double at_ms, std::uint16_t x, std::uint16_t y) {
    constexpr double kTapMs = 200;
    return {.from_ms = at_ms, .to_ms = at_ms + kTapMs, .x = x, .y = y};
}

/// For the trace, which has a line for every call: with "/" for a new line.
std::string in_one_line(std::string text) {
    std::erase(text, '\r');
    std::ranges::replace(text, '\n', '/');
    return text;
}

/// Opens the WiFi page, types the password there and touches OK.
std::vector<ot3::sim::Finger> fingers() {
    constexpr double kFirstLetterMs = 28'000;
    constexpr double kBetweenMs = 900;
    std::vector<ot3::sim::Finger> all = {tap(20'000, 436, 76), tap(22'000, 446, 256), tap(26'000, 130, 146)};
    for (std::size_t letter = 0; letter < kTyped.size(); ++letter) {
        all.push_back(tap(kFirstLetterMs + (kBetweenMs * static_cast<double>(letter)), 133, 360));
    }
    all.push_back(tap(34'000, 427, 438));
    return all;
}

/// The name in the tile, on the page, on the console and as it is stored again with the typed password, and the whole
/// log. Of the password the trace says only whether it was stored.
Lines run_with(const std::string& name) {
    return run_application(
        [&](Board& board) {
            board.connect_aht20();
            board.connect_gt911(0x5D, fingers());
            board.wifi().answers = true;
            board.wifi().stored_name = name;
            board.wifi().stored_password = kPassword;
            const auto log = std::make_shared<PrintedText>();
            board.wifi().router = name;
            board.kernel().at(16'000, [&board] { board.console().typed = "wifi scan\n"; });
            board.kernel().at(
                19'000, [&board] { board.kernel().record("console", {{"text", in_one_line(board.console().shown)}}); });
            note_texts(board, "menu", 25'000);
            note_texts(board, "form", 33'000);
            board.kernel().at(39'000, [&board, log] {
                board.kernel().record("log", {{"text", in_one_line(log->end())}});
                board.kernel().record("typed", {{"stored", board.wifi().stored_password == kTyped ? 1 : 0}});
            });
        },
        40'000);
}

}  // namespace

TEST_CASE("a network name of 32 bytes is whole everywhere") {
    for (const std::string name :
         {"abcdefghijklmnopqrstuvwxyz012345", "Zürich Küche Süd ÄÖÜß 5Gx", "🏠🔥🏠🔥🏠🔥🏠🔥"}) {
        CAPTURE(name);
        REQUIRE(name.size() == 32);
        const Lines trace = run_with(name);
        CHECK(shows(trace, "menu", '[' + name + ']'));
        CHECK(shows(trace, "console", "wifi scan/Searching/" + name + "/End of the search/"));
        CHECK(count(trace, R"("wifi_store", "name": ")" + name + '"') == 1);
        CHECK(shows(trace, "log", ": "));  // there is one
        CHECK(shows(trace, "form", "["));
        CHECK(count(trace, "Xq7") == 0);
    }
}

TEST_CASE("a password that is typed on the screen is stored, and stands nowhere else") {
    const Lines trace = run_with("Home");
    CHECK(count(trace, R"("typed", "stored": 1)") == 1);
    CHECK(shows(trace, "form", "[WiFi Settings]"));
    CHECK(shows(trace, "log", ": "));  // there is one
    CHECK(count(trace, kTyped) == 0);
}
