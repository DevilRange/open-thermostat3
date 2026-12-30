// The first start on the storage of the original: what a household gets that has never opened a settings page.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

#include "cases/trace_lines.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::device_test::words_with_id;
using ot3::sim::Board;

constexpr std::uint8_t kStatusId = 0;
constexpr std::uint8_t kFlowTargetId = 1;
constexpr std::uint8_t kOutsideId = 27;
constexpr std::uint32_t kDataMask = 0xFFFF;
constexpr std::uint32_t kHeatingBit = 0x0100;

/// Heating curve with outside source 3, the weather service of the vendor; target 21.0.
Lines run_with_vendor_weather(float room_c, std::optional<std::uint16_t> boiler_outside) {
    return run_application(
        [=](Board& board) {
            board.connect_aht20(room_c);
            board.connect_gt911(0x5D);
            if (boiler_outside.has_value()) {
                board.set_boiler_value(kOutsideId, *boiler_outside);
            }
            auto& settings = board.flash_namespace("ot-thermostat");
            settings["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
            settings["HeatingAlgo"] = {.type = 'b', .content = {1}};
            settings["OutTempSrc"] = {.type = 'b', .content = {3}};
            settings["roomSp"] = {.type = 'x', .content = {0x00, 0x00, 0xA8, 0x41}};
        },
        60'000);
}

bool asks_for_heat(const Lines& trace) {
    return std::ranges::any_of(words_with_id(trace, kStatusId),
                               [](std::uint32_t word) { return (word & kHeatingBit) != 0; });
}

}  // namespace

TEST_CASE("moving in with the vendor's weather service: the curve heats, with the boiler's value or as at 0 degrees") {
    struct Case {
        std::optional<std::uint16_t> boiler_outside;
        std::uint32_t flow_target;
    };
    for (const Case& now : {Case{std::nullopt, 0x3600}, Case{0x0A00, 0x2A00}}) {  // unknown: 54; 10 degrees: 42
        CAPTURE(now.flow_target);
        const Lines trace = run_with_vendor_weather(18.0F, now.boiler_outside);
        const auto targets = words_with_id(trace, kFlowTargetId);
        REQUIRE_FALSE(targets.empty());
        CHECK((targets.back() & kDataMask) == now.flow_target);
        CHECK(asks_for_heat(trace));
        CHECK(count(trace, R"("key": "OutTempSrc", "value")") == 0);  // the stored 3 stays
    }
}

TEST_CASE("moving in with the vendor's weather service: a warm room is not heated") {
    CHECK_FALSE(asks_for_heat(run_with_vendor_weather(25.0F, std::nullopt)));
    CHECK_FALSE(asks_for_heat(run_with_vendor_weather(25.0F, 0x0A00)));
}
