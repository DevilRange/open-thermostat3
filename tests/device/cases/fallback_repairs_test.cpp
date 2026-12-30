// The built-in sensor stands in for a room temperature that is sent to the unit (F01), in the whole device program:
// what wrong values, an early start and a hold have to do with it. The rules are tested in core/.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

#include "cases/bluetooth_bench.h"
#include "cases/flash_entries.h"
#include "cases/long_run.h"
#include "nvs_storage.h"
#include "ot3/difference_store.h"
#include "settings_part.h"
#include "sim/trace.h"

namespace {

using namespace ot3::device_test;
using ot3::schedule::HoldMode;
using ot3::sim::Board;
using Texts = std::vector<std::string>;

constexpr double kMinuteMs = 60'000.0;
constexpr float kBuiltinC = 21.5F;  // the warm case of the thermostat; the room has 19.5
constexpr int kLimitMinutes = 16;   // a sent value is used for so long
constexpr std::uint8_t kRoomTargetId = 16;
constexpr std::uint8_t kBluetooth = 2;  // the setting `tempSource`
constexpr int kFirstNoteMin = 359;      // of a run with a late difference

/// A value once a minute, from one minute to another.
void send_each_minute(Visits& visits, int from_min, int to_min, const std::string& value) {
    for (int minute = from_min; minute < to_min; ++minute) {
        visits.at((minute * kMinuteMs) + 15'000, send_room(value));
    }
}

/// The user's broker sends the room temperature, the fallback is on, and the difference of the sensors is not known.
void prepare_sent_room(Board& board) {
    prepare_heating(board, kPid, kPushed);
    board.connect_aht20(kBuiltinC);
    board.break_panel();  // drawing takes most of the time of a simulation
    board.flash_namespace("nvs1/ot3")["sensorFallback"] = {.type = 'b', .content = {1}};
}

/// A schedule with an early start: 21 degrees at 13:05, the unit starts at 12:00. What the storage gets of the learned
/// warm-up rate, once an hour. The room gets warm in the first case; in the second one the sender falls silent.
long writes_of_the_rate(bool sender_fails) {
    constexpr int kSilentFromMin = 10;
    const auto prepare = [sender_fails](Board& board) {
        prepare_sent_room(board);
        auto& settings = board.flash_namespace("ot-thermostat");
        settings["roomSp"] = number_entry(19.0F);
        settings["learnM0"] = number_entry(30.0F);
        settings["tz"] = text_entry("UTC0");
        settings["scheduleEn"] = {.type = 'b', .content = {1}};
        settings["schedule"] = text_entry(R"({"mo":[{"t":"00:00","v":19},{"t":"13:05","v":21}]})");
        Visits visits;
        send_each_minute(visits, 0, kSilentFromMin, "19.0");
        if (!sender_fails) {
            send_each_minute(visits, kSilentFromMin, kSilentFromMin + kLimitMinutes, "19.5");
            send_each_minute(visits, kSilentFromMin + kLimitMinutes, 61, "21.0");
        }
        visits.at(40 * kMinuteMs, note_values).at(60 * kMinuteMs, note_values);
        visits.add_to(board);
    };
    const Lines trace = run_application(prepare, 62 * 60'000);
    CHECK(all_of(trace, "roomFallback") == Texts(2, sender_fails ? "true" : "false"));
    CHECK(all_of(trace, "c_target") == Texts(2, R"("21.0")"));  // the early start has begun, and goes on
    return count(trace, R"("key": "learnM0")");
}

/// A thermometer that shows 2 K less than the built-in sensor, on from 12:00. It falls silent when the difference is
/// almost known (6 h of both) and comes back for 3 minutes: too short to be used again, but it teaches the rest. Before
/// that the schedule asks for 23 degrees at 18:40 and starts early, with the value of the built-in sensor. In the end
/// the room gets warm. Hybrid heats; the values are noted once a minute from 17:59 on.
Lines run_with_a_late_difference() {
    constexpr int kSilentFromMin = 355;  // the built-in sensor takes over 1.5 minutes later
    constexpr int kBackFromMin = 364;
    constexpr int kBackToMin = 367;
    constexpr int kWarmFromMin = 385;
    constexpr int kEndMin = 7 * 60;  // the learned warm-up rate is kept once an hour
    constexpr int kMostSecondsOfWork = 240;
    const auto prepare = [](Board& board) {
        prepare_heating(board, kHybrid, kBluetooth, kMostSecondsOfWork);
        board.connect_aht20(kBuiltinC);
        board.break_panel();
        board.flash_namespace("nvs1/ot3")["sensorFallback"] = {.type = 'b', .content = {1}};
        auto& settings = board.flash_namespace("ot-thermostat");
        settings["bleSensorAddr"] = text_entry(kAddress);
        settings["roomSp"] = number_entry(19.0F);
        settings["learnM0"] = number_entry(30.0F);
        settings["tz"] = text_entry("UTC0");
        settings["scheduleEn"] = {.type = 'b', .content = {1}};
        settings["schedule"] = text_entry(R"({"mo":[{"t":"00:00","v":19},{"t":"17:59","v":19},{"t":"18:40","v":23}]})");
        constexpr double kPacketEveryMs = 10'000;
        std::uint8_t number = 0;
        for (double time_ms = kPacketEveryMs; time_ms < kBackToMin * kMinuteMs; time_ms += kPacketEveryMs) {
            if (time_ms < kSilentFromMin * kMinuteMs || time_ms >= kBackFromMin * kMinuteMs) {
                board.kernel().at(time_ms,
                                  [&board, packet = packet_with(1'950, ++number)] { board.radio().send(packet); });
            }
        }
        board.kernel().at(kWarmFromMin * kMinuteMs, [&board] { board.connect_aht20(kBuiltinC + 4.0F); });
        Visits visits;
        for (int minute = kFirstNoteMin; minute < kEndMin; ++minute) {
            visits.at(minute * kMinuteMs, note_values);
        }
        visits.add_to(board);
    };
    return run_application(prepare, (kEndMin + 2) * 60'000);
}

}  // namespace

TEST_CASE("F01: 20 minutes of 60 degrees from the broker, then nothing: the built-in sensor heats a cold room") {
    constexpr int kWrongFromMin = 5;
    constexpr int kSilentFromMin = 25;
    const Lines trace = run_application(
        [](Board& board) {
            prepare_sent_room(board);
            board.flash_namespace("nvs1/ot3")["roomSensDiff"] = difference_entry(kPushed, "", -2.0F);
            Visits visits;
            send_each_minute(visits, 0, kWrongFromMin, "19.5");
            send_each_minute(visits, kWrongFromMin, kSilentFromMin, "60");
            visits.at(70 * kMinuteMs, note_values);
            visits.add_to(board);
        },
        75 * 60'000);
    CHECK(all_of(trace, "roomFallback") == Texts{"true"});
    // The unit knew -2 K from 360 minutes; 35 with +3 K, the limit, make -1.56 K of it: 19.9 degrees.
    CHECK(all_of(trace, "c_current") == Texts{R"("19.9")"});
    CHECK(asked_for(trace, 70 * kMinuteMs, 75 * kMinuteMs) == "heat");
}

TEST_CASE("F01: a sender that falls silent in an early start does not change the learned warm-up rate") {
    CHECK(writes_of_the_rate(false) == 1);
    CHECK(writes_of_the_rate(true) == 0);
}

TEST_CASE("F01: a difference that becomes known in a fallback is no open window for Hybrid and teaches no rate") {
    const Lines trace = run_with_a_late_difference();
    const Texts rooms = all_of(trace, "c_current");
    const auto known = std::ranges::find(rooms, R"("19.5")");
    REQUIRE(known != rooms.begin());
    REQUIRE(known != rooms.end());
    CHECK(*std::prev(known) == R"("21.5")");  // the jump
    const Texts fallback = all_of(trace, "roomFallbackMin");
    CHECK(std::ranges::count(fallback, "-") == 0);  // neither at the jump nor later has the thermometer been back
    const Texts targets = all_of(trace, "c_target");
    CHECK(targets.front() == R"("19.0")");
    CHECK(std::ranges::count(targets, R"("23.0")") == std::ssize(targets) - 1);  // the early start goes on
    CHECK(rooms.back() == R"("23.5")");                                          // and the room got warm
    CHECK(std::ranges::count(all_of(trace, "openWindow"), "true") == 0);
    CHECK(asked_for(trace, (kFirstNoteMin + 2) * kMinuteMs, 420 * kMinuteMs) == "heat");
    CHECK(count(trace, R"("key": "learnM0")") == 0);
}

TEST_CASE("F01: target, boost and hold are the same whether the room sensor works or not, and only the failure shows") {
    static constexpr std::size_t kMinutes = 45;
    constexpr std::size_t kSilentFromMin = 3;    // so the built-in sensor takes over in minute 18, during the boost
    constexpr std::size_t kSilentUntilMin = 25;  // back 5 minutes later, while the user is away
    const auto run_with = [](bool sender_fails) {
        return run_application(
            [sender_fails](Board& board) {
                prepare_sent_room(board);
                Visits visits;
                for (std::size_t minute = 0; minute < kMinutes; ++minute) {
                    if (!sender_fails || minute < kSilentFromMin || minute >= kSilentUntilMin) {
                        visits.at((static_cast<double>(minute) * kMinuteMs) + 15'000, send_room("19.5"));
                    }
                    const double after_ms = (static_cast<double>(minute) * kMinuteMs) + 20'000;
                    if (minute == 10) {
                        visits.at(after_ms, hold(HoldMode::Boost, 23.0F, 15));
                    } else if (minute == 27) {
                        visits.at(after_ms, hold(HoldMode::Away, 17.0F, 0));
                    } else if (minute == 38) {
                        visits.at(after_ms, hold(HoldMode::Off, 0.0F, 0));
                    }
                    visits.at(after_ms + 20'000, note_values);
                }
                visits.add_to(board);
            },
            kMinutes * 60'000);
    };
    const Lines works = run_with(false);
    const Lines fails = run_with(true);
    const auto seen = [](const Lines& trace, const std::string& key) {
        const Texts all = all_of(trace, key);
        REQUIRE(all.size() == kMinutes);
        return Texts{all[5], all[22], all[28], all[44]};
    };
    CHECK(words_with_id(fails, kRoomTargetId) == words_with_id(works, kRoomTargetId));
    for (const char* const key : {"c_target", "holdMode", "holdUntil"}) {
        CAPTURE(key);
        CHECK(all_of(fails, key) == all_of(works, key));
    }
    CHECK(seen(fails, "c_target") == Texts{R"("21.0")", R"("23.0")", R"("17.0")", R"("21.0")"});
    CHECK(seen(fails, "holdMode") == Texts{R"("off")", R"("boost")", R"("away")", R"("off")"});
    CHECK(seen(works, "roomFallbackMin") == Texts{"-", "-", "-", "-"});
    CHECK(seen(fails, "roomFallbackMin") == Texts{"-", "4", "10", "-"});
    CHECK(seen(fails, "SensorError") == seen(works, "SensorError"));
    CHECK(seen(fails, "c_current") == Texts{R"("19.5")", R"("21.5")", R"("21.5")", R"("19.5")"});
}

TEST_CASE("F01: the flash refuses the learned difference once: it is there a day later, although it has not changed") {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    const auto& flash = board.flash_namespace("nvs1/ot3");
    bool finished = false;
    kernel.start_main([&] {
        ot3::settings::Settings values;
        std::array<char, ot3::app::NvsStorage::kTextBufferBytes> buffer{};
        ot3::app::SettingsPart part(values, buffer);
        part.start_flash();
        part.load();
        ot3::control::SensorDifference difference;
        difference.choose({.source = ot3::control::RoomSource::Pushed});
        int refused = 0;
        std::uint32_t now_ms = 0;
        const auto work_until = [&](std::uint32_t hour) {
            for (; now_ms < hour * 3'600'000; now_ms += 10'000) {
                difference.observe(now_ms, -2.0F);
                refused += ot3::control::store_difference(difference, part.ours(), now_ms) ? 0 : 1;
            }
        };
        board.break_flash(ot3::sim::FlashFault::OwnArea);
        work_until(7);
        CHECK(refused == 1);
        CHECK_FALSE(flash.contains("roomSensDiff"));
        board.break_flash(ot3::sim::FlashFault::None);
        work_until(29);
        CHECK_FALSE(flash.contains("roomSensDiff"));
        work_until(31);
        CHECK(refused == 1);
        const auto stored = flash.find("roomSensDiff");
        CHECK((stored != flash.end() && stored->second.content == difference_entry(kPushed, "", -2.0F).content));
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(1'000);
    CHECK(finished);
}
