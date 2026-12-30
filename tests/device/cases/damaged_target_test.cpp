// A room target in the storage that nobody can have asked for (docs/design-decisions.md, 59): the start of the whole
// device application does not heat a warm room with it.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>

#include "cases/trace_lines.h"
#include "printed_text.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::device_test::words_with_id;
using ot3::sim::Board;
using ot3::sim::FlashEntry;

constexpr std::uint8_t kStatusId = 0;
constexpr std::uint8_t kRoomTargetId = 16;
constexpr std::uint32_t kDataMask = 0xFFFF;
constexpr std::uint32_t kHeatingBit = 0x0100;
constexpr float kWarmRoomC = 24.0F;

template <typename Number>
FlashEntry stored(char type, Number value) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(Number)>>(value);
    return {.type = type, .content = {bytes.begin(), bytes.end()}};
}

/// Mode heat, the other settings with their defaults: PID, limits 5 to 30.
void prepare(Board& board, float room_c, float target_c) {
    board.connect_aht20(room_c);
    board.connect_gt911(0x5D);
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
    settings["roomSp"] = stored('x', target_c);
}

bool asks_for_heat(const Lines& trace) {
    return std::ranges::any_of(words_with_id(trace, kStatusId),
                               [](std::uint32_t word) { return (word & kHeatingBit) != 0; });
}

/// The target that the boiler was told last, in 1/256 degrees.
std::uint32_t target_in_use(const Lines& trace) {
    const auto targets = words_with_id(trace, kRoomTargetId);
    REQUIRE_FALSE(targets.empty());
    return targets.back() & kDataMask;
}

}  // namespace

TEST_CASE("a start with a damaged target in the storage does not heat a warm room, and leaves the entry as it is") {
    struct Case {
        float stored_c;
        std::uint32_t in_use;
    };
    constexpr std::uint32_t k21 = 0x1500;
    constexpr std::uint32_t k5 = 0x0500;
    for (const Case& now :
         {Case{1000.0F, k21}, Case{45.0F, k21}, Case{30.05F, k21}, Case{std::numeric_limits<float>::infinity(), k21},
          Case{std::numeric_limits<float>::quiet_NaN(), k21}, Case{-3.0F, k5}}) {
        CAPTURE(now.stored_c);
        const Lines trace = run_application([&now](Board& board) { prepare(board, kWarmRoomC, now.stored_c); }, 60'000);
        CHECK_FALSE(asks_for_heat(trace));
        CHECK(target_in_use(trace) == now.in_use);
        CHECK(count(trace, R"("key": "roomSp", "value")") == 0);
    }
}

TEST_CASE("a start with a target of 1000 degrees in the storage heats a cold room to 21") {
    const Lines trace = run_application([](Board& board) { prepare(board, 18.0F, 1000.0F); }, 60'000);
    CHECK(asks_for_heat(trace));
    CHECK(target_in_use(trace) == 0x1500);
}

TEST_CASE("a start with a damaged highest limit in the storage does not heat a warm room to a damaged target") {
    const Lines trace = run_application(
        [](Board& board) {
            prepare(board, kWarmRoomC, 200.0F);
            board.flash_namespace("ot-thermostat")["RoomSpMax"] = stored('b', std::uint8_t{255});
        },
        60'000);
    CHECK_FALSE(asks_for_heat(trace));
    CHECK(target_in_use(trace) == 0x1500);
}

TEST_CASE("the end of a stored hold does not heat a warm room to a damaged target from before it") {
    constexpr std::int64_t kNowS = 1'767'000'000;
    constexpr std::int64_t kEndS = kNowS + 40;  // the boiler is told the target after 22 s and after 87 s
    const Lines trace = run_application(
        [](Board& board) {
            prepare(board, kWarmRoomC, 16.0F);
            board.set_clock(kNowS);
            auto& hold = board.flash_namespace("ot-hold");
            hold["mode"] = stored('b', std::uint8_t{2});  // away
            hold["temp"] = stored('x', 16.0F);
            hold["revert"] = stored('x', 1000.0F);
            hold["start"] = stored('l', kNowS - 600);
            hold["until"] = stored('l', kEndS);
            const auto log = std::make_shared<ot3::test::PrintedText>();
            board.kernel().at(5'000, [&board, log] {
                const bool is_named =
                    log->end().find("E plan: revert has a stored value that cannot be used\n") != std::string::npos;
                board.kernel().record("log of the start", {{"names revert", is_named ? 1 : 0}});
            });
        },
        90'000);
    CHECK(count(trace, R"("log of the start", "names revert": 1)") == 1);
    const auto targets = words_with_id(trace, kRoomTargetId);
    REQUIRE_FALSE(targets.empty());
    CHECK((targets.front() & kDataMask) == 0x1000);
    CHECK(target_in_use(trace) == 0x1500);
    CHECK_FALSE(asks_for_heat(trace));
}

TEST_CASE("a schedule point of 1000 degrees does not heat a warm room, the boiler is told 21") {
    constexpr std::int64_t kMonday1020 = 1'767'000'000;  // in the zone that a new unit has
    const Lines trace = run_application(
        [](Board& board) {
            prepare(board, kWarmRoomC, 16.0F);
            board.set_clock(kMonday1020 + 20);
            auto& settings = board.flash_namespace("ot-thermostat");
            const std::string week = R"({"mo":[{"t":"10:21","v":1000}]})";
            FlashEntry entry{.type = 's', .content = {week.begin(), week.end()}};
            entry.content.push_back(0);
            settings["schedule"] = entry;
            settings["scheduleEn"] = stored('b', std::uint8_t{1});
        },
        90'000);
    const auto targets = words_with_id(trace, kRoomTargetId);
    REQUIRE_FALSE(targets.empty());
    CHECK((targets.front() & kDataMask) == 0x1000);
    CHECK(target_in_use(trace) == 0x1500);
    CHECK_FALSE(asks_for_heat(trace));
    CHECK(count(trace, R"("key": "schedule")") == 0);  // the stored schedule stays
}
