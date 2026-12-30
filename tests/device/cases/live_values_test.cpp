// UnitSide::read() sets every field of the values for the broker, whatever was in there: the client keeps one copy and
// fills it again and again, so a forgotten field would go on telling an old value.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "cases/unit_bench.h"
#include "ot3/mqtt_live.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::control::RoomState;
using ot3::device_test::UnitBench;
using ot3::link::BoilerModel;
using ot3::mqtt::BluetoothReport;
using ot3::mqtt::DisplayReport;
using ot3::mqtt::LiveValues;
using ot3::mqtt::SourceReport;
using ot3::network::MainLoop;

template <typename T>
bool same(const T& a, const T& b) {
    return a == b;
}
bool same(float a, float b) {
    return a == b || (std::isnan(a) && std::isnan(b));
}
bool same(const RoomState& a, const RoomState& b) {
    return same(a.raw_c, b.raw_c) && a.valid == b.valid && a.ready == b.ready && a.failed == b.failed;
}
/// The model is copied as a whole, so some of its fields stand for all.
bool same(const BoilerModel& a, const BoilerModel& b) {
    return a.flame == b.flame && a.last_status == b.last_status && same(a.flow_c.value, b.flow_c.value) &&
           a.fault_flags == b.fault_flags && a.product_type == b.product_type;
}
bool same(const SourceReport& a, const SourceReport& b) {
    return a.selected == b.selected && a.connected == b.connected && same(a.temperature_c, b.temperature_c) &&
           a.last_seen_s == b.last_seen_s;
}
bool same(const std::optional<BluetoothReport>& a, const std::optional<BluetoothReport>& b) {
    return a.has_value() == b.has_value() && (!a.has_value() || same(a->temperature_c, b->temperature_c));
}
bool same(const DisplayReport& a, const DisplayReport& b) {
    return a.level == b.level && a.lit == b.lit && a.dimmed == b.dimmed && a.ambient_light == b.ambient_light;
}

constexpr std::size_t kFields = 28;

std::vector<std::string_view> differences(const LiveValues& a, const LiveValues& b) {
    // A new field stops the compiler here. Then add it to the list below and to other_values().
    [[maybe_unused]] const auto& [f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14, f15, f16, f17, f18, f19,
                                  f20, f21, f22, f23, f24, f25, f26, f27, f28] = a;
    const std::array<std::pair<std::string_view, bool>, kFields> fields{{
        {"room", same(a.room, b.room)},
        {"room_filtered_c", same(a.room_filtered_c, b.room_filtered_c)},
        {"outside_c", same(a.outside_c, b.outside_c)},
        {"flow_setpoint_c", same(a.flow_setpoint_c, b.flow_setpoint_c)},
        {"boiler", same(a.boiler, b.boiler)},
        {"boiler_lost", same(a.boiler_lost, b.boiler_lost)},
        {"cooling_requested", same(a.cooling_requested, b.cooling_requested)},
        {"integral", same(a.integral, b.integral)},
        {"integral_restored", same(a.integral_restored, b.integral_restored)},
        {"wired_c", same(a.wired_c, b.wired_c)},
        {"builtin_c", same(a.builtin_c, b.builtin_c)},
        {"bluetooth", same(a.bluetooth, b.bluetooth)},
        {"pushed_room", same(a.pushed_room, b.pushed_room)},
        {"builtin", same(a.builtin, b.builtin)},
        {"wired", same(a.wired, b.wired)},
        {"pushed_outside", same(a.pushed_outside, b.pushed_outside)},
        {"diyless", same(a.diyless, b.diyless)},
        {"open_weather_map", same(a.open_weather_map, b.open_weather_map)},
        {"weather_api", same(a.weather_api, b.weather_api)},
        {"hold", same(a.hold, b.hold)},
        {"curve_outside", same(a.curve_outside, b.curve_outside)},
        {"room_fallback", same(a.room_fallback, b.room_fallback)},
        {"display", same(a.display, b.display)},
        {"uptime_s", same(a.uptime_s, b.uptime_s)},
        {"wifi_rssi_dbm", same(a.wifi_rssi_dbm, b.wifi_rssi_dbm)},
        {"burner", a.burner.is_on == b.burner.is_on && a.burner.now_s == b.burner.now_s},
        {"burner_times", a.burner_times == b.burner_times},
        {"burner_was_announced", same(a.burner_was_announced, b.burner_was_announced)},
    }};
    std::vector<std::string_view> result;
    for (const auto& [name, is_same] : fields) {
        if (!is_same) {
            result.push_back(name);
        }
    }
    return result;
}

/// Nothing in here is a default, and nothing is what the bench has.
LiveValues other_values() {
    constexpr SourceReport kOther{.selected = true, .connected = true, .temperature_c = 77.0F, .last_seen_s = 7777};
    BoilerModel boiler;
    boiler.flame = true;
    boiler.last_status = 0x7F;
    boiler.flow_c = {.value = 77.0F, .state = ot3::link::ValueState::Valid};
    boiler.fault_flags = 0x77;
    boiler.product_type = 77;
    ot3::control::BurnerReport burner;
    burner.is_on = true;
    burner.now_s = 7777;
    return {
        .room = {.raw_c = 77.0F, .valid = true, .ready = true, .failed = true},
        .room_filtered_c = 77.0F,
        .outside_c = 77.0F,
        .flow_setpoint_c = 77.0F,
        .boiler = boiler,
        .boiler_lost = true,
        .cooling_requested = true,
        .integral = 77.0F,
        .integral_restored = true,
        .wired_c = 77.0F,
        .builtin_c = 77.0F,
        .bluetooth =
            BluetoothReport{
                .connected = true,
                .battery_mv = 7777,
                .battery_percent = 77,
                .humidity_percent = 77,
                .temperature_c = 77.0F,
                .packet_loss_percent = 77,
                .rssi_dbm = -77,
                .last_seen_s = 7777,
            },
        .pushed_room = kOther,
        .builtin = kOther,
        .wired = kOther,
        .pushed_outside = kOther,
        .diyless = kOther,
        .open_weather_map = kOther,
        .weather_api = kOther,
        .hold = {.mode = ot3::schedule::HoldMode::Vacation, .temperature_c = 77.0F, .until_s = 7777},
        .curve_outside = ot3::control::CurveOutside::Origin::Last,
        .room_fallback = true,
        .burner = burner,
        .burner_times = {.until_s = 7777, .rest_until_s = 7777, .aside_until_s = 7777},
        .burner_was_announced = true,
        .display = {.level = 77, .lit = true, .dimmed = true, .ambient_light = 7777},
        .uptime_s = 7777,
        .wifi_rssi_dbm = -77,
    };
}

}  // namespace

TEST_CASE("the values for the broker do not depend on what was there before") {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    const ot3::sim::Board board(kernel);
    bool finished = false;
    kernel.start_main([&] {
        const auto bench = std::make_unique<UnitBench>();
        bench->start();
        LiveValues fresh;
        LiveValues used = other_values();
        CHECK(differences(fresh, used).size() == kFields);
        CHECK(bench->unit().in_main_loop([&](MainLoop& main) {
            main.read(fresh);
            main.read(used);
        }));
        for (const std::string_view field : differences(fresh, used)) {
            FAIL_CHECK("not set: ", field);
        }
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(60'000);
    CHECK(finished);
}
