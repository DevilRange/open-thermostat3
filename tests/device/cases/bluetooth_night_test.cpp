// The whole application through a cold night with a Bluetooth thermometer as the room sensor: what the boiler is asked
// for while the thermometer or the radio lets it down, with and without the fallback to the built-in sensor (F01).
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "cases/bluetooth_bench.h"
#include "cases/flash_entries.h"
#include "cases/trace_lines.h"
#include "ot3/sensors_ble_packet.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::difference_entry;
using ot3::device_test::kAddress;
using ot3::device_test::Lines;
using ot3::device_test::packet_with;
using ot3::device_test::run_application;
using ot3::device_test::SentWord;
using ot3::device_test::text_entry;
using ot3::device_test::words_to_boiler;
using ot3::sim::Board;

constexpr double kMinuteMs = 60'000.0;
constexpr double kHourMs = 60 * kMinuteMs;
constexpr double kPacketEveryMs = 2'500.0;
constexpr double kFailsAfterMin = 1.5;  // without a packet, with values every 10 s (specs/05b, 7.4)
constexpr float kRoomC = 19.5F;         // the target is 21, so the unit has to heat
constexpr float kBuiltinC = 21.5F;      // the warm case of the thermostat: without correction no heating
constexpr std::uint8_t kStatus = 0;
constexpr std::uint8_t kRoomTemperature = 24;
constexpr std::uint8_t kBluetooth = 2;  // the setting `tempSource`

/// Minutes of the night in which something is wrong.
struct Trouble {
    double from_min = 0.0;
    double to_min = 0.0;
    [[nodiscard]] bool is_at(double time_ms) const {
        return time_ms >= from_min * kMinuteMs && time_ms < to_min * kMinuteMs;
    }
};

struct Night {
    double hours = 1.0;
    bool fallback = false;
    bool is_difference_known = false;   ///< of the two sensors; it takes 6 h to learn
    std::vector<Trouble> silent{};      ///< the thermometer sends nothing
    std::vector<Trouble> impossible{};  ///< it sends 327 degrees
    std::function<void(Board&)> prepare = [](Board&) {};
};

Lines run(const Night& night) {
    return run_application(
        [&night](Board& board) {
            board.connect_aht20(kBuiltinC);
            board.break_panel();  // drawing takes most of the time of a simulation
            auto& settings = board.flash_namespace("ot-thermostat");
            settings["chMode"] = text_entry("heat");
            settings["roomSp"] = {.type = 'x', .content = {0x00, 0x00, 0xA8, 0x41}};  // 21.0
            settings["tempSource"] = {.type = 'i', .content = {kBluetooth, 0, 0, 0}};
            settings["bleSensorAddr"] = text_entry(kAddress);
            auto& ours = board.flash_namespace("nvs1/ot3");
            ours["sensorFallback"] = {.type = 'b', .content = {static_cast<std::uint8_t>(night.fallback ? 1 : 0)}};
            if (night.is_difference_known) {
                ours["roomSensDiff"] = difference_entry(kBluetooth, kAddress, kRoomC - kBuiltinC);
            }
            std::uint32_t number = 0;
            for (double time_ms = kPacketEveryMs; time_ms < night.hours * kHourMs; time_ms += kPacketEveryMs) {
                ++number;
                const auto is_now = [time_ms](const Trouble& trouble) { return trouble.is_at(time_ms); };
                if (std::ranges::any_of(night.silent, is_now)) {
                    continue;
                }
                const float sent_c = std::ranges::any_of(night.impossible, is_now) ? 327.0F : kRoomC;
                constexpr float kHundredths = 100.0F;
                constexpr std::uint32_t kSentSoOften = 4;
                const auto counter = static_cast<std::uint8_t>(number / kSentSoOften);
                board.kernel().at(time_ms, [&board, counter, sent_c] {
                    board.radio().send(packet_with(static_cast<std::int16_t>(sent_c * kHundredths), counter));
                });
            }
            night.prepare(board);
        },
        static_cast<std::uint32_t>(night.hours * kHourMs));
}

/// What the boiler hears of one data ID in a part of the night.
std::vector<std::uint16_t> data_of(const std::vector<SentWord>& words, std::uint8_t id, const Trouble& time) {
    std::vector<std::uint16_t> data;
    for (const SentWord& sent : words) {
        if (((sent.word >> 16U) & 0xFFU) == id && time.is_at(sent.time_ms)) {
            data.push_back(static_cast<std::uint16_t>(sent.word));
        }
    }
    return data;
}

/// Smallest and largest room temperature that the boiler hears.
std::pair<float, float> rooms(const std::vector<SentWord>& words, const Trouble& time) {
    constexpr float kFractions = 256.0F;
    const std::vector<std::uint16_t> data = data_of(words, kRoomTemperature, time);
    REQUIRE_FALSE(data.empty());
    const auto [lowest, highest] = std::ranges::minmax_element(data);
    return {static_cast<float>(*lowest) / kFractions, static_cast<float>(*highest) / kFractions};
}

bool heats_all_the_time(const std::vector<SentWord>& words, const Trouble& time) {
    constexpr std::uint16_t kHeating = 0x0100;
    const std::vector<std::uint16_t> data = data_of(words, kStatus, time);
    REQUIRE_FALSE(data.empty());
    return std::ranges::all_of(data, [](std::uint16_t word) { return (word & kHeating) != 0; });
}

bool never_heats(const std::vector<SentWord>& words, const Trouble& time) {
    constexpr std::uint16_t kHeating = 0x0100;
    const std::vector<std::uint16_t> data = data_of(words, kStatus, time);
    REQUIRE_FALSE(data.empty());
    return std::ranges::none_of(data, [](std::uint16_t word) { return (word & kHeating) != 0; });
}

/// The boiler hears something at least every 2 s, whatever happens to the radio.
void check_link(const std::vector<SentWord>& words, double hours) {
    constexpr double kLongestGapMs = 2'000.0;
    REQUIRE_FALSE(words.empty());
    double before_ms = 0.0;
    for (const SentWord& sent : words) {
        if (sent.time_ms - before_ms > kLongestGapMs) {
            FAIL_CHECK("no word from " << before_ms << " to " << sent.time_ms);
        }
        before_ms = sent.time_ms;
    }
    CHECK(before_ms > (hours * kHourMs) - kLongestGapMs);
}

}  // namespace

TEST_CASE("a night with a Bluetooth thermometer and the fallback: the heating goes on whatever happens (F01)") {
    // Silent, back, silent again and again as with an empty battery, and a radio that does not answer.
    constexpr double kHours = 2.0;
    const Trouble silence{.from_min = 10, .to_min = 30};
    const Trouble dead_radio{.from_min = 90, .to_min = 110};
    Night night{.hours = kHours, .fallback = true, .is_difference_known = true, .silent = {silence}};
    for (int turn = 0; turn < 8; ++turn) {  // 1 min of packets, 4 min without
        const double from_min = 40.0 + (5.0 * turn);
        night.silent.push_back({.from_min = from_min + 1, .to_min = from_min + 5});
    }
    night.prepare = [dead_radio](Board& board) {
        board.kernel().at(dead_radio.from_min * kMinuteMs, [&board] { board.radio().set_answering(false); });
        board.kernel().at(dead_radio.to_min * kMinuteMs, [&board] { board.radio().set_answering(true); });
    };
    const std::vector<SentWord> words = words_to_boiler(run(night));
    check_link(words, kHours);
    const Trouble after_the_start{.from_min = 2, .to_min = kHours * 60};
    CHECK(heats_all_the_time(words, after_the_start));
    const auto [lowest, highest] = rooms(words, after_the_start);
    CHECK(lowest == doctest::Approx(static_cast<double>(kRoomC)).epsilon(0.005));  // no step at any of the changes
    CHECK(highest == doctest::Approx(static_cast<double>(kRoomC)).epsilon(0.005));
}

TEST_CASE(
    "the same without the fallback: the heating stops with the thermometer and starts with it, as in the original") {
    constexpr double kHours = 1.0;
    const Trouble silence{.from_min = 20, .to_min = 40};
    const std::vector<SentWord> words = words_to_boiler(run({.hours = kHours, .silent = {silence}}));
    check_link(words, kHours);
    CHECK(heats_all_the_time(words, {.from_min = 2, .to_min = silence.from_min + kFailsAfterMin - 0.5}));
    CHECK(never_heats(words, {.from_min = silence.from_min + kFailsAfterMin + 0.5, .to_min = silence.to_min}));
    CHECK(heats_all_the_time(words, {.from_min = silence.to_min + 1, .to_min = 60}));
}

TEST_CASE("a thermometer that reports 327 degrees, once and for 20 minutes: the heating goes on") {
    constexpr double kHours = 1.0;
    const Trouble once{.from_min = 10, .to_min = 10.2};
    const Trouble long_time{.from_min = 20, .to_min = 40};
    const std::vector<SentWord> words = words_to_boiler(
        run({.hours = kHours, .fallback = true, .is_difference_known = true, .impossible = {once, long_time}}));
    check_link(words, kHours);
    const Trouble after_the_start{.from_min = 2, .to_min = 60};
    CHECK(heats_all_the_time(words, after_the_start));
    const auto [lowest, highest] = rooms(words, after_the_start);
    CHECK(lowest == doctest::Approx(static_cast<double>(kRoomC)).epsilon(0.005));
    CHECK(highest == doctest::Approx(static_cast<double>(kRoomC)).epsilon(0.005));
}

TEST_CASE("O1: the radio refuses every scan until it is reset: the heating goes on, and boiler and thermometer too") {
    constexpr double kHours = 1.0;
    const auto hangs = [](Board& board) {
        board.kernel().at(20 * kMinuteMs, [&board] { board.radio().link().hang_attempt(); });
    };
    const Lines trace = run({.hours = kHours, .prepare = hangs});
    CHECK(count(trace, "ble_hs_sched_reset") == 1);
    const std::vector<SentWord> words = words_to_boiler(trace);
    check_link(words, kHours);
    CHECK(heats_all_the_time(words, {.from_min = 2, .to_min = kHours * 60}));
}

TEST_CASE("a radio that fails at the start: with the fallback the built-in sensor takes over after 3 minutes") {
    constexpr double kHours = 0.5;
    const auto broken = [](Board& board) { board.radio().break_start(); };
    const std::vector<SentWord> words = words_to_boiler(run({.hours = kHours, .fallback = true, .prepare = broken}));
    check_link(words, kHours);
    const auto [lowest, highest] = rooms(words, {.from_min = 5, .to_min = 30});
    CHECK(lowest ==
          doctest::Approx(static_cast<double>(kBuiltinC)).epsilon(0.005));  // nothing is known about the difference
    CHECK(highest == doctest::Approx(static_cast<double>(kBuiltinC)).epsilon(0.005));
}
