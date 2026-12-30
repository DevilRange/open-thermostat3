// How long a room temperature counts that came over MQTT, in the whole device program: 16 minutes from its arrival
// (B64), also across the wrap of the millisecond counter (B01), and never again after that.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "cases/long_run.h"

namespace {

using ot3::device_test::all_of;
using ot3::device_test::check_across_the_wrap;
using ot3::device_test::kPid;
using ot3::device_test::kPushed;
using ot3::device_test::Lines;
using ot3::device_test::note_values;
using ot3::device_test::Prepare;
using ot3::device_test::prepare_heating;
using ot3::device_test::run_application;
using ot3::device_test::seconds_of;
using ot3::device_test::send_room;
using ot3::device_test::Visits;
using ot3::sim::Board;
using Texts = std::vector<std::string>;

const std::string kGood = R"("OK")";
const std::string kFailed = R"("FAILED")";
constexpr double kLimitMs = 16 * 60'000;

/// A visit comes up to a quarter of a second late, so an age can be a second less than planned.
void check_ages(const Lines& trace, const std::vector<long>& expected_s) {
    const std::vector<long> found_s = seconds_of(trace, "sensorLastSeen");
    REQUIRE(found_s.size() == expected_s.size());
    for (std::size_t note = 0; note < found_s.size(); ++note) {
        CAPTURE(note);
        CHECK(found_s[note] <= expected_s[note]);
        CHECK(found_s[note] >= expected_s[note] - 1);
    }
}

}  // namespace

// The counter begins again between the two values, in the middle of the second one's life, and just after its end.
TEST_CASE("B01, B64: a pushed room temperature lasts its 16 minutes across the wrap") {
    const Prepare prepare = [](Board& board) {
        prepare_heating(board, kPid, kPushed);
        Visits visits;
        visits.at(40'000, note_values).at(50'000, send_room("20.1"));  // before that none has ever come
        visits.at(55'000, note_values).at(61'000, note_values).at(70'000, send_room("20.4")).at(75'000, note_values);
        for (const double time_ms : {1'029'500, 1'032'000, 1'050'000}) {
            visits.at(time_ms, note_values);
        }
        visits.add_to(board);
    };
    const Lines usual = check_across_the_wrap(prepare, 1'055'000, {60'000, 500'000, 1'030'500});
    CHECK(all_of(usual, "sensorState") == Texts{R"("Waiting...")", kGood, kGood, kGood, kGood, kFailed, kFailed});
    check_ages(usual, {0, 5, 11, 5, 959, 962, 980});
    const Texts rooms = all_of(usual, "c_current");
    REQUIRE(rooms.size() == 7);
    CHECK(Texts(rooms.begin() + 1, rooms.begin() + 5) == Texts{R"("20.1")", R"("20.1")", R"("20.4")", R"("20.4")"});
}

TEST_CASE("B01, B64: a pushed room temperature that is just too old a minute before the wrap stays so across it") {
    constexpr double kSentMs = 50'000;
    constexpr double kTooOldMs = kSentMs + kLimitMs + 2'000;  // the visit and the pass after it take their time
    constexpr int kNotesOfTheOld = 13;
    const Prepare prepare = [](Board& board) {
        prepare_heating(board, kPid, kPushed);
        Visits visits;
        visits.at(kSentMs, send_room("20.1")).at(kTooOldMs - 10'000, note_values);
        for (int note = 0; note < kNotesOfTheOld; ++note) {
            visits.at(kTooOldMs + (note * 10'000), note_values);
        }
        visits.add_to(board);
    };
    const Lines usual = check_across_the_wrap(prepare, 1'140'000, {kTooOldMs + 60'000, kTooOldMs + 1'000});
    Texts states(kNotesOfTheOld + 1, kFailed);
    states.front() = kGood;
    CHECK(all_of(usual, "sensorState") == states);
    std::vector<long> ages_s;
    for (int note = 0; note <= kNotesOfTheOld; ++note) {
        ages_s.push_back(952 + (10L * note));
    }
    check_ages(usual, ages_s);
}

// Its own age goes over the end of the counter too, a minute after the clock. The days are left out in ten steps, each
// like a program that stood still for so long.
TEST_CASE("B01, B64: a pushed room temperature of 49.7 days ago does not come back to life") {
    constexpr std::size_t kNotesAfterTheDays = 30;
    const Lines trace = run_application(
        [](Board& board) {
            constexpr std::uint64_t kStepUs = 429'484'730'000;  // ten of them: two minutes less than the counter holds
            prepare_heating(board, kPid, kPushed);
            for (std::uint64_t step = 1; step <= 10; ++step) {
                board.kernel().at(100'000.0 + (1'000.0 * static_cast<double>(step)),
                                  [&board, step] { board.kernel().set_boot_time_us(kStepUs * step); });
            }
            Visits visits;
            visits.at(50'000, send_room("20.1")).at(60'000, note_values);
            for (std::size_t note = 0; note < kNotesAfterTheDays; ++note) {
                visits.at(112'000.0 + (3'000.0 * static_cast<double>(note)), note_values);
            }
            visits.add_to(board);
        },
        202'000);
    Texts states(kNotesAfterTheDays + 1, kFailed);
    states.front() = kGood;
    CHECK(all_of(trace, "sensorState") == states);
    // The page counts right up to 24 days and stays there (spec 03c, 4.3).
    constexpr long k24DaysS = 24L * 24 * 60 * 60;
    const std::vector<long> ages_s = seconds_of(trace, "sensorLastSeen");
    REQUIRE(ages_s.size() == kNotesAfterTheDays + 1);
    CHECK(std::all_of(ages_s.begin() + 1, ages_s.end(), [](long age_s) { return age_s >= k24DaysS; }));
}
