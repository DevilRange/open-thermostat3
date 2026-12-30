// The 32-bit counter of milliseconds begins again after 49.7 days. In the original the link to the boiler stops then
// for good (B01). Here the whole device program runs across that moment, and must do everything as in a run that is
// nowhere near it: the same calls of the hardware at the same times, the same values for page and broker.
// The simulated clock stands still while a task works. Two tasks that read it at the same moment, but on different
// sides of the wrap, are therefore in tests/unit/ot_link_test.cpp.
// The lock that keeps the unit awake while an answer arrives does not show here either, because the stop byte releases
// it in the same pass: tests/unit/stm_rx_lock_test.cpp.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "cases/long_run.h"
#include "ot3/schedule.h"

namespace {

using ot3::device_test::all_of;
using ot3::device_test::asked_for;
using ot3::device_test::check_across_the_wrap;
using ot3::device_test::first_difference;
using ot3::device_test::hold;
using ot3::device_test::kBuiltin;
using ot3::device_test::kFlow;
using ot3::device_test::kHybrid;
using ot3::device_test::kMondayNoonS;
using ot3::device_test::kPid;
using ot3::device_test::kStatus;
using ot3::device_test::Lines;
using ot3::device_test::longest_silence_ms;
using ot3::device_test::note_values;
using ot3::device_test::Prepare;
using ot3::device_test::prepare_heating;
using ot3::device_test::run_application;
using ot3::device_test::started_before_the_wrap;
using ot3::device_test::tap;
using ot3::device_test::time_of_answer;
using ot3::device_test::Visits;
using ot3::sim::Board;
using Texts = std::vector<std::string>;

/// OpenTherm: the boiler hears from the thermostat at least so often.
constexpr double kLongestSilenceMs = 1'150;

/// Finger, hold and boost on both sides of the first minute. The finger leaves the display at 50 s and at 125 s.
void prepare_two_minutes(Board& board) {
    prepare_heating(board, kPid, kBuiltin);
    board.connect_gt911(0x5D, {tap(49'000, 240, 20), tap(124'000, 240, 20)});
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["DispDimTout"] = {.type = 'b', .content = {15}};
    settings["DispOffTout"] = {.type = 'b', .content = {25}};
    Visits visits;
    visits.at(20'000, hold(ot3::schedule::HoldMode::Boost, 23.0F, 1));
    for (const double time_ms : {30'000, 59'800, 60'000, 60'300, 79'500, 81'500}) {
        visits.at(time_ms, note_values);
    }
    visits.at(90'000, hold(ot3::schedule::HoldMode::Away, 15.0F, 1));
    for (const double time_ms : {145'000, 149'500, 151'500}) {
        visits.at(time_ms, note_values);
    }
    visits.add_to(board);
}

}  // namespace

// The expected values follow from the rules: a hold of one minute ends one minute after its start (spec 03b, 4.5), the
// display dims 15 s and goes off 25 s after the finger has left it (spec 05c, 5).
TEST_CASE("B01: finger, boost, hold, boiler and display across the wrap, as at any other time") {
    const Lines usual = check_across_the_wrap(prepare_two_minutes, 160'000, {60'000, 1'000});
    CHECK(first_difference(usual, run_application(prepare_two_minutes, 160'000)) == "");  // or no comparison says much
    const std::string boost_end = std::to_string(kMondayNoonS + 80);
    const std::string away_end = std::to_string(kMondayNoonS + 150);
    CHECK(all_of(usual, "holdMode") == Texts{R"("boost")", R"("boost")", R"("boost")", R"("boost")", R"("boost")",
                                             R"("off")", R"("away")", R"("away")", R"("off")"});
    CHECK(all_of(usual, "holdUntil") ==
          Texts{boost_end, boost_end, boost_end, boost_end, boost_end, "null", away_end, away_end, "null"});
    CHECK(all_of(usual, "c_target") == Texts{R"("23.0")", R"("23.0")", R"("23.0")", R"("23.0")", R"("23.0")",
                                             R"("21.0")", R"("15.0")", R"("15.0")", R"("21.0")"});
    CHECK(all_of(usual, "dispLit") ==
          Texts{"false", "true", "true", "true", "false", "false", "true", "true", "false"});
    const Texts dimmed = all_of(usual, "dispDim");
    REQUIRE(dimmed.size() == 9);
    CHECK(Texts{dimmed[1], dimmed[2], dimmed[3], dimmed[6], dimmed[7]} ==
          Texts{"false", "false", "false", "true", "true"});
    CHECK(asked_for(usual, 10'000, 90'000) == "heat");  // 19 °C in the room
    CHECK(asked_for(usual, 93'000, 150'000) == "no heat");
    CHECK(asked_for(usual, 153'000, 160'000) == "heat");
    CHECK(longest_silence_ms(usual, 10'000, 160'000) <= kLongestSilenceMs);
}

// The STM32 has 2 s for an answer, then the next word goes out (spec 02, 4.4).
TEST_CASE("B01: a boiler that answers late, or too late, while the counter begins again") {
    constexpr double kLongestWithoutAnswerMs = 2'000 + kLongestSilenceMs;
    for (const double delay_ms : {1'900.0, 2'100.0}) {
        CAPTURE(delay_ms);
        const Prepare late = [delay_ms](Board& board) {
            prepare_heating(board, kPid, kBuiltin);
            board.kernel().at(56'000, [&board, delay_ms] { board.set_boiler_delay_ms(delay_ms); });
            board.kernel().at(64'000, [&board] { board.set_boiler_delay_ms(100); });
            Visits().at(75'000, note_values).add_to(board);
        };
        const Lines usual = check_across_the_wrap(late, 80'000, {60'000, 58'500});
        CHECK(longest_silence_ms(usual, 10'000, 56'000) <= kLongestSilenceMs);
        CHECK(longest_silence_ms(usual, 56'000, 68'000) <= kLongestWithoutAnswerMs);
        CHECK(longest_silence_ms(usual, 68'000, 80'000) <= kLongestSilenceMs);
        CHECK(asked_for(usual, 10'000, 80'000) == "heat");
        // The end of the 2 s falls on exactly 0, which must not count as "none" either.
        const std::vector<ot3::device_test::SentWord> words = ot3::device_test::words_to_boiler(usual);
        const auto sent = std::ranges::find_if(words, [](const auto& word) { return word.time_ms > 57'000; });
        REQUIRE(sent != words.end());
        const Prepare zero = started_before_the_wrap(late, sent->time_ms + 2'000);
        CHECK(first_difference(usual, run_application(zero, 80'000)) == "");
    }
}

TEST_CASE("B01: the counter begins again at any moment between a word and the answer to it") {
    constexpr std::uint32_t kEndMs = 25'000;
    const Prepare prepare = [](Board& board) { prepare_heating(board, kPid, kBuiltin); };
    const Lines usual = run_application(prepare, kEndMs);
    const std::vector<ot3::device_test::SentWord> words = ot3::device_test::words_to_boiler(usual);
    REQUIRE(words.size() > 40);
    CHECK(longest_silence_ms(usual, 10'000, kEndMs) <= kLongestSilenceMs);
    const double sent_ms = words.at(30).time_ms;
    const double next_ms = words.at(31).time_ms;
    CAPTURE(sent_ms);
    CAPTURE(next_ms);
    std::vector<double> moments{sent_ms - 1, sent_ms, sent_ms + 1, next_ms - 1};
    for (double moment = sent_ms + 10; moment < next_ms; moment += 50) {
        moments.push_back(moment);
    }
    // 100 ms after an answer a new word may go out. If the end of these 100 ms is exactly 0, that must not count as
    // "none" (spec 02, 9.1): then nothing would ever go out again.
    const double answered_ms = time_of_answer(usual, sent_ms);
    REQUIRE(answered_ms < next_ms);
    for (const double after_ms : {98, 99, 100, 101, 102}) {
        moments.push_back(answered_ms + after_ms);
    }
    for (const double moment : moments) {
        CAPTURE(moment);
        CHECK(first_difference(usual, run_application(started_before_the_wrap(prepare, moment), kEndMs)) == "");
    }
}

// A burn of 45 s is shorter than the 180 s that Hybrid wants. The pause after it lasts at least 300 s, and with water
// that stays hot three times as long, not longer (spec 04, H1): from 50 s to 950 s.
TEST_CASE("B01, B70: Hybrid with a short burn, whose pause runs across the wrap") {
    const Prepare prepare = [](Board& board) {
        prepare_heating(board, kHybrid, kBuiltin);
        board.set_boiler_value(kFlow, 0x4100);                                                           // 65 °C
        board.kernel().at(50'000, [&board] { board.set_boiler_value_while_heating(kStatus, 0x0002); });  // flame off
        Visits visits;
        for (const double time_ms : {45'000, 59'900, 60'200, 400'000, 945'000, 960'000}) {
            visits.at(time_ms, note_values);
        }
        visits.add_to(board);
    };
    const Lines usual = check_across_the_wrap(prepare, 970'000, {60'000, 949'000});
    const Texts states = all_of(usual, "state");
    REQUIRE(states.size() == 6);
    const Texts expected{"|burn-hold|", "|off-lock|", "|off-lock|", "|off-lock|", "|off-lock|", "|demand|"};
    for (std::size_t note = 0; note < states.size(); ++note) {
        CAPTURE(note);
        CAPTURE(states[note]);
        CHECK(states[note].find(expected[note]) != std::string::npos);
    }
    CHECK(asked_for(usual, 10'000, 50'000) == "heat");
    CHECK(asked_for(usual, 54'000, 949'000) == "no heat");
    CHECK(asked_for(usual, 955'000, 970'000) == "heat");
}
