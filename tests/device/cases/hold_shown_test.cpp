// What everybody sees after a start with a hold and limits that the original has stored: one target in all places.
#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "cases/unit_bench.h"
#include "json.h"
#include "json_printer.h"
#include "live_message.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_state.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::device_test::UnitBench;
using ot3::schedule::HoldMode;
using ot3::sim::Board;
using ot3::sim::FlashEntry;

FlashEntry stored(float value) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(float)>>(value);
    return {.type = 'x', .content = {bytes.begin(), bytes.end()}};
}
FlashEntry stored(std::uint8_t value) {
    return {.type = 'b', .content = {value}};
}

struct Shown {
    float page_c;
    float screen_c;
    float home_assistant_c;
    std::string hold;  ///< on the page
};

Shown shown(UnitBench& bench) {
    Shown result{};
    CHECK(bench.unit().in_main_loop([&](ot3::network::MainLoop& main) {
        static std::array<char, 8192> buffer;
        ot3::network::Readings readings;
        main.read(readings);
        ot3::network::JsonPrinter page(buffer);
        page.open_object();
        ot3::network::write_live_state(page, main.settings(), readings);
        page.close_object();
        result.page_c = std::stof(ot3::json::parse(page.result().value_or("too long"))["c_target"].text());
        result.hold = ot3::schedule::text_of(readings.hold.mode);
        ot3::mqtt::LiveValues live;
        main.read(live);
        const auto state = ot3::mqtt::write_state(ot3::mqtt::DeviceId(ot3::mqtt::MacAddress{}), main.settings(), live,
                                                  false, {}, buffer);
        result.home_assistant_c =
            static_cast<float>(ot3::json::parse(state.value_or("too long"))["targetTemperature"].number());
    }));
    result.screen_c = ot3::app::screen_view(bench.values, {}, {}).heating.room_target_c;
    return result;
}

struct Case {
    float target_c;
    float hold_c;
    float in_use_c;
    HoldMode mode;
};

void check_after_a_start(const Case& now) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    board.flash_namespace("ot-thermostat")["roomSp"] = stored(now.target_c);
    board.flash_namespace("ot-thermostat")["RoomSpMax"] = stored(std::uint8_t{20});
    board.flash_namespace("ot-hold")["mode"] = stored(static_cast<std::uint8_t>(HoldMode::Away));
    board.flash_namespace("ot-hold")["temp"] = stored(now.hold_c);
    board.flash_namespace("ot-hold")["revert"] = stored(18.0F);
    bool finished = false;
    kernel.start_main([&] {
        const auto bench = std::make_unique<UnitBench>();
        bench->settings.start_flash();
        bench->settings.load();
        bench->start();
        bench->plan.pass({.now_ms = 1'000,
                          .unix_s = 0,
                          .room_c = 19.0F,
                          .room_known = true,
                          .on_fallback = false,
                          .is_corrected = false,
                          .outside_c = 5.0F});
        const Shown result = shown(*bench);
        CHECK(result.page_c == now.in_use_c);
        CHECK(result.screen_c == now.in_use_c);
        CHECK(result.home_assistant_c == now.in_use_c);
        CHECK(result.hold == ot3::schedule::text_of(now.mode));
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(1'000);
    CHECK(finished);
}

}  // namespace

TEST_CASE("a start with a stored hold and a lower limit: page, screen and Home Assistant show the same target") {
    constexpr std::array kCases = {
        Case{.target_c = 27, .hold_c = 27, .in_use_c = 20, .mode = HoldMode::Away},
        Case{.target_c = 18, .hold_c = 27, .in_use_c = 18, .mode = HoldMode::Off},  // not the hold of this target
    };
    for (const Case& now : kCases) {
        CAPTURE(now.target_c);
        CAPTURE(now.hold_c);
        check_after_a_start(now);
    }
}
