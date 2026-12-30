// Targets that the original has stored, whatever its limits are: the mere start changes none of them.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "cases/trace_lines.h"
#include "scenarios.h"

namespace {

using ot3::device_test::Lines;
using ot3::sim::Board;
using ot3::sim::Finger;
using ot3::sim::FlashEntry;

const std::string kOriginal = "ot-thermostat";
constexpr std::uint8_t kFlowTargetId = 1;
constexpr std::uint8_t kRoomTargetId = 16;

FlashEntry number(std::uint8_t value) {
    return {.type = 'b', .content = {value}};
}

/// Lowest target 25, highest 18, as /save-config of the original accepts it; target 21; mode manual with 0 degrees.
Board::Namespace swapped_limits() {
    return {
        {"chMode", {.type = 's', .content = {'h', 'e', 'a', 't', 0}}},
        {"RoomSpMin", number(25)},
        {"RoomSpMax", number(18)},
        {"roomSp", {.type = 'x', .content = {0x00, 0x00, 0xA8, 0x41}}},
        {"manualSetpoint", {.type = 'x', .content = {0x00, 0x00, 0x00, 0x00}}},
    };
}

/// A line for every one of these settings that is not as it was before the start.
void compare_stored(Board& board, double time_ms) {
    board.kernel().at(time_ms, [&board] {
        const Board::Namespace& stored = board.flash_namespace(kOriginal);
        for (const auto& [name, before] : swapped_limits()) {
            const auto now = stored.find(name);
            const bool is_same =
                now != stored.end() && now->second.type == before.type && now->second.content == before.content;
            board.kernel().record(is_same ? "stored as before" : "stored value changed", {{"name", name}});
        }
    });
}

Lines run_unit(std::vector<Finger> fingers, std::uint32_t end_ms) {
    return ot3::device_test::run_application(
        [&](Board& board) {
            board.connect_aht20(19.0F);
            board.connect_gt911(0x5D, std::move(fingers));
            board.flash_namespace(kOriginal) = swapped_limits();
            compare_stored(board, end_ms - 100.0);
        },
        end_ms);
}

/// What was written to the storage of the settings.
Lines writes(const Lines& trace) {
    Lines found;
    std::ranges::copy_if(trace, std::back_inserter(found), [](const std::string& line) {
        return line.find("nvs_set") != std::string::npos || line.find("nvs_erase") != std::string::npos;
    });
    return found;
}

/// The room target that the boiler was told last, in 1/256 degrees.
std::uint32_t target_in_use(const Lines& trace) {
    const std::vector<std::uint32_t> words = ot3::device_test::words_with_id(trace, kRoomTargetId);
    REQUIRE_FALSE(words.empty());
    return words.back() & 0xFFFFU;
}

}  // namespace

TEST_CASE("a start with swapped limits and a flow target of 0 changes nothing in the storage, and 21 degrees stay 21") {
    const Lines trace = run_unit({}, 40'000);
    CHECK(ot3::device_test::count(trace, "stored as before") == 5);
    CHECK(ot3::device_test::count(trace, "stored value changed") == 0);
    CHECK(target_in_use(trace) == 0x1500U);
}

TEST_CASE("the unit writes no setting that nobody has changed, not even one with a stored value outside its limits") {
    constexpr std::uint32_t kUntilAfterHourlySaveMs = 3'700'000;  // what was learned about the boiler, at 3,605 s
    struct Case {
        std::string name;
        Board::Namespace changes;  ///< against swapped_limits()
        std::uint32_t room_target;
        std::optional<std::uint32_t> flow_target;
        int limits_told = 0;  ///< a CH max that the boiler has taken is remembered once, to be undone later (B79)
    };
    const FlashEntry degrees_65{.type = 'x', .content = {0x00, 0x00, 0x82, 0x42}};
    const FlashEntry degrees_45{.type = 'x', .content = {0x00, 0x00, 0x34, 0x42}};
    const FlashEntry degrees_35{.type = 'x', .content = {0x00, 0x00, 0x0C, 0x42}};
    const FlashEntry manual{.type = 's', .content = {'m', 'a', 'n', 'u', 'a', 'l', 0}};
    const std::vector<Case> cases{
        {.name = "swapped limits", .changes = {}, .room_target = 0x1500, .flow_target = std::nullopt},
        {.name = "manual, 65 degrees with CH max 45",
         .changes = {{"chMode", manual}, {"manualSetpoint", degrees_65}, {"chLimit", degrees_45}},
         .room_target = 0x1500,
         .flow_target = 0x2D00,
         .limits_told = 1},
        {.name = "target 35 above 5 to 30, outside source of the vendor",
         .changes =
             {{"roomSp", degrees_35}, {"RoomSpMin", number(5)}, {"RoomSpMax", number(30)}, {"OutTempSrc", number(3)}},
         .room_target = 0x1500,
         .flow_target = std::nullopt},
        {.name = "target 21 below 22 to 30",
         .changes = {{"RoomSpMin", number(22)}, {"RoomSpMax", number(30)}},
         .room_target = 0x1600,
         .flow_target = std::nullopt},
    };
    for (const Case& now : cases) {
        CAPTURE(now.name);
        const Lines trace = ot3::device_test::run_application(
            [&](Board& board) {
                board.connect_aht20(19.0F);
                board.connect_gt911(0x5D);
                auto& stored = board.flash_namespace(kOriginal);
                stored = swapped_limits();
                stored["mqttIdTopics"] = number(1);  // the original has it from its first start on
                for (const auto& [name, entry] : now.changes) {
                    stored[name] = entry;
                }
            },
            kUntilAfterHourlySaveMs);
        std::size_t learned = 0;
        int limits_told = 0;
        for (const std::string& line : writes(trace)) {
            if (line.find(R"("key": "capUnsup")") != std::string::npos ||
                line.find(R"("key": "capKey")") != std::string::npos) {
                ++learned;
            } else if (line.find(R"("key": "capChLimit", "value": 45)") != std::string::npos) {
                ++limits_told;
            } else {
                FAIL_CHECK(line);
            }
        }
        CHECK(learned == 2);
        CHECK(limits_told == now.limits_told);
        CHECK(target_in_use(trace) == now.room_target);
        if (now.flow_target) {
            CHECK((ot3::device_test::words_with_id(trace, kFlowTargetId).back() & 0xFFFFU) == *now.flow_target);
        }
    }
}

TEST_CASE("a target above its limit: the start lowers the one in use and writes nothing, also not in the first hour") {
    const Lines trace = ot3::device_test::run_application(
        [](Board& board) {
            board.connect_aht20(19.0F);
            board.connect_gt911(0x5D);
            auto& stored = board.flash_namespace(kOriginal);
            stored = swapped_limits();  // with 21 degrees
            stored["RoomSpMin"] = number(5);
            stored["RoomSpMax"] = number(20);
            stored["mqttIdTopics"] = number(1);
        },
        3'600'000);
    for (const std::string& line : writes(trace)) {
        FAIL_CHECK(line);
    }
    CHECK(target_in_use(trace) == 0x1400U);
}

TEST_CASE("the plus button of the dial goes on from 21 degrees, also with swapped limits") {
    const Lines trace = run_unit({{.from_ms = 20'000, .to_ms = 20'200, .x = 278, .y = 440}}, 60'000);
    CHECK(ot3::device_test::count(trace, "stored as before") == 4);
    CHECK(ot3::device_test::count(trace, R"("stored value changed", "name": "roomSp")") == 1);
    CHECK(target_in_use(trace) == 0x1580U);
}
