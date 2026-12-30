// The heating curve in a reduced start (design decision 68): the weather services are not asked, so it does not wait
// for their first value. How the curve then goes on: tests/unit/control_left_out_test.cpp.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "cases/crash_starts.h"
#include "cases/trace_lines.h"
#include "scenarios.h"
#include "sim/board.h"

namespace {

using ot3::device_test::Lines;
using ot3::sim::Board;

constexpr std::uint8_t kBuiltIn = 0;
constexpr std::uint8_t kWeatherApi = 4;
constexpr std::uint8_t kOpenWeatherMap = 5;

/// Heating by the curve with standard values, 54 degrees at 0 outside, in a cold room. Key and position are entered:
/// without them the curve would not wait in any start.
void heat_by_curve(Board& board, std::uint8_t outside_source) {
    ot3::device_test::heat_cold_room(board, kBuiltIn);
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["HeatingAlgo"] = {.type = 'b', .content = {1}};
    settings["OutTempSrc"] = {.type = 'b', .content = {outside_source}};
    settings["weatherApi"] = {.type = 's', .content = ot3::device_test::stored_text("0123456789abcdef")};
    settings["openWeatherApi"] = {.type = 's', .content = ot3::device_test::stored_text("0123456789abcdef")};
    settings["locationLat"] = {.type = 'x', .content = {0x00, 0x00, 0x34, 0x42}};  // 45.0
    settings["locationLng"] = {.type = 'x', .content = {0x00, 0x00, 0x34, 0x42}};
}

/// The flow temperatures that the boiler was told, in 1/256 degrees.
std::vector<std::uint32_t> flow_targets(const Lines& trace) {
    constexpr std::uint8_t kFlowTargetId = 1;
    std::vector<std::uint32_t> values = ot3::device_test::words_with_id(trace, kFlowTargetId);
    std::ranges::transform(values, values.begin(), [](std::uint32_t word) { return word & 0xFFFFU; });
    return values;
}

}  // namespace

TEST_CASE("reduced start: the heating curve works with 0 degrees outside at once, in both steps") {
    constexpr std::uint32_t kFlowAtZero = 0x3600;  // 54.0
    for (const std::uint8_t source : {kWeatherApi, kOpenWeatherMap}) {
        CAPTURE(source);
        const auto start = [=](std::uint32_t crashes) {
            return ot3::device_test::run_application(
                [=](Board& board) {
                    heat_by_curve(board, source);
                    ot3::device_test::crash(board, crashes);
                },
                60'000);
        };
        const Lines full = start(4);  // it waits 15 minutes for the first value
        CHECK_FALSE(ot3::device_test::asks_for_heat(full));
        CHECK(std::ranges::count(flow_targets(full), kFlowAtZero) == 0);
        for (const std::uint32_t crashes : {5U, 6U}) {
            CAPTURE(crashes);
            const Lines reduced = start(crashes);
            REQUIRE(ot3::device_test::asks_for_heat(reduced));
            CHECK(ot3::device_test::wishes(reduced, true).front().time_ms < 15'000);  // as soon as the room is known
            CHECK(std::ranges::count(flow_targets(reduced), kFlowAtZero) > 0);
        }
    }
}
