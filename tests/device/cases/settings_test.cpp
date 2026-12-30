// Settings in the flash storage of the unit (spec 03a, 4.1 and 4.2), with the simulated NVS.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <utility>

#include "boiler_part.h"
#include "nvs_storage.h"
#include "ot3/board/time.h"
#include "scenarios.h"
#include "screen_part.h"
#include "settings_mapping.h"
#include "settings_part.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::app::NvsStorage;
using ot3::app::SettingsPart;
using ot3::network::Storage;
using ot3::settings::Id;
using ot3::settings::Settings;
using ot3::sim::FlashFault;

/// Runs `body` as the main task of a unit with this flash storage.
void run_with(const std::function<void(ot3::sim::Board&)>& prepare, const std::function<void(ot3::sim::Board&)>& body) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    prepare(board);
    bool finished = false;
    kernel.start_main([&] {
        body(board);
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(60'000);
    CHECK(finished);
}

}  // namespace

TEST_CASE("every kind of entry comes back as it was written, also with a text of the greatest length") {
    run_with([](auto&) {},
             [](ot3::sim::Board& board) {
                 std::array<char, NvsStorage::kTextBufferBytes> buffer{};
                 NvsStorage storage(buffer);
                 REQUIRE(storage.open("test"));
                 CHECK(ot3::write_number(storage, "byte", std::uint8_t{236}));
                 CHECK(ot3::write_number(storage, "whole", std::int32_t{-5}));
                 CHECK(ot3::write_number(storage, "number", 35.0F));
                 CHECK(ot3::read_number<std::uint8_t>(storage, "byte") == 236);
                 CHECK(ot3::read_number<std::int32_t>(storage, "whole") == -5);
                 CHECK(ot3::read_number<float>(storage, "number") == 35.0F);
                 CHECK_FALSE(ot3::read_number<float>(storage, "whole").has_value());
                 CHECK(board.flash_namespace("test")["number"].content == ot3::sim::Bytes{0x00, 0x00, 0x0C, 0x42});

                 const std::string longest(ot3::Storage::kLongestText, 'x');
                 std::array<std::byte, 5000> target{};
                 CHECK(storage.write("text", ot3::StoredType::Text, std::as_bytes(std::span(longest))));
                 CHECK(storage.read("text", ot3::StoredType::Text, target) == longest.size());
                 const std::string too_long(ot3::Storage::kLongestText + 1, 'x');
                 CHECK_FALSE(storage.write("text", ot3::StoredType::Text, std::as_bytes(std::span(too_long))));
                 storage.erase("text");
                 CHECK_FALSE(storage.read("text", ot3::StoredType::Text, target).has_value());
             });
}

TEST_CASE("settings of the original are taken over, a change is saved after 5 s") {
    run_with(
        [](ot3::sim::Board& board) {
            auto& stored = board.flash_namespace("ot-thermostat");
            stored["chMin"] = {.type = 'x', .content = {0x00, 0x00, 0x14, 0x42}};     // 37.0
            stored["pidFloor"] = {.type = 'x', .content = {0x00, 0x00, 0x20, 0x42}};  // 40.0
            stored["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
            stored["mqttIp"] = {.type = 's', .content = {'h', 'a', 0}};
        },
        [](ot3::sim::Board& board) {
            Settings values;
            std::array<char, NvsStorage::kTextBufferBytes> buffer{};
            SettingsPart part(values, buffer);
            part.load();
            const auto control = ot3::app::control_settings(values);
            CHECK(control.heating.mode == ot3::control::HeatingMode::Heat);
            CHECK(control.heating.ch_min_c == 37.0F);
            CHECK(control.heating.pid_floor_c == 0.0F);  // ours is never looked for in the place of the original
            CHECK(control.hot_water.enabled);
            CHECK(control.boiler.master_id == 255);
            CHECK(control.boiler.max_modulation_percent == 100);
            CHECK(control.boiler.repeat_max_modulation);
            CHECK(board.flash_namespace("ot-thermostat")["mqttIdTopics"].content == ot3::sim::Bytes{0});
            CHECK_FALSE(part.take_changes().any);

            values.set<Id::ChMin>(40.0F);
            CHECK(part.take_changes().any);
            CHECK_FALSE(part.take_changes().any);
            const auto& entry = board.flash_namespace("ot-thermostat")["chMin"].content;
            part.save_if_due(ot3::board::now_ms());
            ot3::board::wait_ms(4'999);
            part.save_if_due(ot3::board::now_ms());
            CHECK(entry == ot3::sim::Bytes{0x00, 0x00, 0x14, 0x42});
            ot3::board::wait_ms(1);
            part.save_if_due(ot3::board::now_ms());
            CHECK(entry == ot3::sim::Bytes{0x00, 0x00, 0x20, 0x42});
        });
}

namespace {

/// A unit with stored settings, whose storage has this fault, right after load().
void run_loaded(FlashFault fault, bool only_once, const std::function<void(ot3::sim::Board&, SettingsPart&)>& body) {
    run_with(
        [&](ot3::sim::Board& board) {
            board.flash_namespace("ot-thermostat")["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
            board.break_flash(fault, only_once);
        },
        [&](ot3::sim::Board& board) {
            Settings values;
            std::array<char, NvsStorage::kTextBufferBytes> buffer{};
            SettingsPart part(values, buffer);
            part.start_flash();
            part.load();
            body(board, part);
        });
}

void press_reset(SettingsPart& part, ot3::screen::ResetKind kind) {
    ot3::app::RestartRequest restart;
    ot3::network::Network network;
    ot3::app::PlanPart plan(part.values(), part.places(), {});
    ot3::app::BluetoothPart bluetooth;
    ot3::app::ScreenActions actions(part, plan, network, bluetooth, restart);
    const std::uint32_t pressed_ms = ot3::board::now_ms();
    actions.reset(kind);
    CHECK_FALSE(restart.is_due(pressed_ms + 2'999));
    CHECK(restart.is_due(pressed_ms + 3'000));
}

}  // namespace

TEST_CASE("a storage that cannot be opened: defaults with the mode off, changes work and are not saved (B144)") {
    for (const auto& [fault, state] :
         {std::pair{FlashFault::Init, Storage::NoFlash}, std::pair{FlashFault::Open, Storage::Closed}}) {
        run_loaded(fault, false, [&](ot3::sim::Board& board, SettingsPart& part) {
            CHECK(part.storage() == state);
            CHECK(ot3::app::control_settings(part.values()).heating.mode == ot3::control::HeatingMode::Off);
            part.values().set<Id::ChMin>(40.0F);
            CHECK(part.take_changes().any);
            part.save_now();
            CHECK(ot3::app::control_settings(part.values()).heating.ch_min_c == 40.0F);
            CHECK(board.flash_namespace("ot-thermostat").size() == 1);  // what was stored is still there
        });
    }
}

TEST_CASE("the highest water temperature counts at once and stays, also if it cannot be saved (B144)") {
    for (const FlashFault fault : {FlashFault::Init, FlashFault::Open, FlashFault::Write}) {
        run_loaded(fault, false, [](ot3::sim::Board& /*board*/, SettingsPart& part) {
            part.values().set<Id::ChLimit>(45.0F);
            CHECK(part.take_changes().any);
            part.save_now();
            CHECK_FALSE(part.take_changes().any);
            ot3::app::BoilerPart boiler;
            boiler.start(0, part.capabilities());
            boiler.tell({.orders = ot3::app::first_orders(ot3::app::control_settings(part.values())),
                         .time = {},
                         .unix_time_s = 0,
                         .hybrid = ot3::app::hybrid_settings(part.values())});
            CHECK(boiler.pass(500).send);
            CHECK(boiler.state().flow_cap_c == 45.0F);
        });
    }
}

TEST_CASE("a storage that opens at the second try is as good as any other (B144)") {
    for (const FlashFault fault : {FlashFault::Init, FlashFault::Open}) {
        run_loaded(fault, true, [](ot3::sim::Board& /*board*/, SettingsPart& part) {
            CHECK(part.storage() == Storage::Works);
            CHECK(ot3::board::now_ms() == 100);
            CHECK(ot3::app::control_settings(part.values()).heating.mode == ot3::control::HeatingMode::Heat);
        });
    }
}

TEST_CASE("while the storage is closed every reset erases it, otherwise none does (B144)") {
    using ot3::screen::ResetKind;
    for (const ResetKind kind : {ResetKind::Everything, ResetKind::Wifi, ResetKind::Settings}) {
        for (const FlashFault fault : {FlashFault::Init, FlashFault::Open}) {
            run_loaded(fault, false, [&](ot3::sim::Board& board, SettingsPart& part) {
                press_reset(part, kind);
                CHECK(board.flash_namespace("ot-thermostat").empty());
                part.save_now();  // before the restart: nothing comes back
                CHECK(board.flash_namespace("ot-thermostat").empty());
            });
        }
        run_loaded(FlashFault::None, false, [&](ot3::sim::Board& board, SettingsPart& part) {
            press_reset(part, kind);
            CHECK(board.flash_namespace("ot-thermostat").contains("chMode"));
        });
    }
}

TEST_CASE("numbers outside of the known choices, as they can come from storage") {
    Settings values;
    values.set<Id::HeatingAlgo>(9);
    CHECK(ot3::app::control_settings(values).heating.algorithm == ot3::control::Algorithm::Pid);
    CHECK(values.set(Id::ChMode, std::string_view("party")));
    CHECK(ot3::app::control_settings(values).heating.mode == ot3::control::HeatingMode::Off);
    values.set<Id::IntSensOffs>(236);
    CHECK(ot3::app::control_settings(values).sensors.room_offset_steps == -20);
    const std::string long_zone(100, 'z');
    CHECK(values.set(Id::Tz, std::string_view(long_zone)));
    CHECK(ot3::app::time_settings(values).zone.back() == '\0');
}

TEST_CASE("fallback to the built-in sensor: the switch and the address of the sensor reach the control (F01)") {
    Settings values;
    CHECK_FALSE(ot3::app::control_settings(values).sensors.fallback_to_builtin);
    values.set<Id::SensorFallback>(true);
    CHECK(values.set(Id::BleSensorAddr, std::string_view("a4:c1:38:01:02:03")));
    const ot3::control::SensorSettings sensors = ot3::app::control_settings(values).sensors;
    CHECK(sensors.fallback_to_builtin);
    CHECK(sensors.ble_address == ot3::sensors::usable_address("a4:c1:38:01:02:03"));
    CHECK(sensors.ble_address != ot3::sensors::BleAddressText{});
}

TEST_CASE("a storage that was never opened has nothing to read and refuses to write") {
    run_with([](ot3::sim::Board&) {},
             [](ot3::sim::Board&) {
                 std::array<char, NvsStorage::kTextBufferBytes> buffer{};
                 NvsStorage storage(buffer);
                 std::array<std::byte, 16> target{};
                 for (const auto type : {ot3::StoredType::U8, ot3::StoredType::I32, ot3::StoredType::U32,
                                         ot3::StoredType::I64, ot3::StoredType::Blob, ot3::StoredType::Text}) {
                     CHECK_FALSE(storage.read("chMin", type, target).has_value());
                     CHECK_FALSE(storage.write("chMin", type, std::span(target).first(1)));
                 }
                 storage.erase("chMin");
             });
}

TEST_CASE("the switch for the detection of open windows reaches Hybrid (F06)") {
    Settings values;
    CHECK(ot3::app::hybrid_settings(values).detect_open_window);
    values.set<Id::OpenWindowEn>(false);
    CHECK_FALSE(ot3::app::hybrid_settings(values).detect_open_window);
}

TEST_CASE("what Hybrid has learned: 1 and less means nothing, and what is not known is not stored") {
    Settings values;
    const ot3::hybrid::LearnedValues at_first = ot3::app::learned_values(values);
    CHECK(std::isnan(at_first.design_flow_c));
    CHECK(std::isnan(at_first.steady_flow_c));
    CHECK(std::isnan(at_first.lowest_flow_c));
    CHECK(at_first.demand_hours == 0.0F);

    ot3::app::set_learned_values(values, {.design_flow_c = 58.5F, .lowest_flow_c = 41.0F, .demand_hours = 12.0F});
    ot3::app::set_learned_values(values, {.demand_hours = 13.0F});  // the rest is not known this time
    CHECK(values.get<Id::LearnTflow>() == 0.0F);
    const ot3::hybrid::LearnedValues stored = ot3::app::learned_values(values);
    CHECK(stored.design_flow_c == 58.5F);
    CHECK(std::isnan(stored.steady_flow_c));
    CHECK(stored.lowest_flow_c == 41.0F);
    CHECK(stored.demand_hours == 13.0F);
    values.set<Id::LearnFad>(1.0F);
    CHECK(std::isnan(ot3::app::learned_values(values).design_flow_c));
}
