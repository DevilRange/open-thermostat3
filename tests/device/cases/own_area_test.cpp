// Our own partition `nvs1` (docs/features/F11, B.2): everything of ours is stored there, and no fault of it touches the
// settings of the original, the start or the heating.
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "bluetooth_part.h"
#include "cases/trace_lines.h"
#include "nvs_storage.h"
#include "ot3/board/time.h"
#include "ot3/our_entries.h"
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
using ot3::screen::ResetKind;
using ot3::settings::Id;
using ot3::settings::Settings;
using ot3::sim::Board;
using ot3::sim::FlashEntry;
using ot3::sim::FlashFault;

const std::string kOriginal = "ot-thermostat";
const std::string kOurs = "nvs1/ot3";
const std::string kUpdateRecord = "nvs1/ot3-update";

const FlashEntry kHeat{.type = 's', .content = {'h', 'e', 'a', 't', 0}};
const FlashEntry kFloor38{.type = 'x', .content = {0x00, 0x00, 0x18, 0x42}};

/// Runs `body` as the main task of a unit that is in use: mode "heat", PID floor 38, a hold and a record of an update.
void run_unit(FlashFault fault, const std::function<void(Board&)>& body) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    board.flash_namespace(kOriginal)["chMode"] = kHeat;
    board.flash_namespace(kOurs)["pidFloor"] = kFloor38;
    board.flash_namespace(kOurs)["holdLeft"] = {.type = 'u', .content = {1, 0, 0, 0}};
    board.flash_namespace(kUpdateRecord)["record"] = {.type = 'x', .content = {1}};
    board.break_flash(fault);
    bool finished = false;
    kernel.start_main([&] {
        body(board);
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(60'000);
    CHECK(finished);
}

/// The settings from the start to the end of one run of the unit.
void start_settings(const std::function<void(SettingsPart&)>& body) {
    Settings values;
    std::array<char, NvsStorage::kTextBufferBytes> buffer{};
    SettingsPart part(values, buffer);
    part.start_flash();
    part.load();
    body(part);
}

void reset_and_restart(SettingsPart& part, ResetKind kind) {
    ot3::app::RestartRequest restart;
    ot3::network::Network network;
    ot3::app::PlanPart plan(part.values(), part.places(), {});
    ot3::app::BluetoothPart bluetooth;
    ot3::app::ScreenActions(part, plan, network, bluetooth, restart).reset(kind);
    part.save_now();
}

}  // namespace

TEST_CASE("the PID floor goes to our own partition, never to the original's, and is back after a restart") {
    run_unit(FlashFault::None, [](Board& board) {
        start_settings([](SettingsPart& part) {
            CHECK(part.ours_are_stored());
            CHECK(ot3::app::control_settings(part.values()).heating.pid_floor_c == 38.0F);
            part.values().set<Id::PidFloor>(40.0F);
            CHECK(part.take_changes().any);
            part.save_now();
            CHECK(part.values().not_stored().none());
        });
        start_settings(
            [](SettingsPart& part) { CHECK(ot3::app::control_settings(part.values()).heating.pid_floor_c == 40.0F); });
        CHECK_FALSE(board.flash_namespace(kOriginal).contains("pidFloor"));
    });
}

TEST_CASE("that the boiler has an outside sensor stands in our own partition (B11)") {
    run_unit(FlashFault::None, [](Board& board) {
        start_settings([](SettingsPart& part) {
            ot3::link::CapabilityRecord record = part.capabilities();
            CHECK_FALSE(record.outside_was_not_zero);
            record.outside_was_not_zero = true;
            part.set_capabilities(record);
        });
        start_settings([](SettingsPart& part) { CHECK(part.capabilities().outside_was_not_zero); });
        CHECK_FALSE(board.flash_namespace(kOriginal).contains("capOutSeen"));
    });
}

TEST_CASE("the CH max that the boiler has from us stands in our own partition, and a reset leaves it there (B79)") {
    run_unit(FlashFault::None, [](Board& board) {
        start_settings([](SettingsPart& part) {
            ot3::link::CapabilityRecord record = part.capabilities();
            CHECK(record.ch_limit_c == 0);
            record.ch_limit_c = 55;
            part.set_capabilities(record);
            CHECK(part.capabilities() == record);
        });
        start_settings([](SettingsPart& part) {
            CHECK(part.capabilities().ch_limit_c == 55);
            part.reset();
            part.save_now();
        });
        start_settings([](SettingsPart& part) { CHECK(part.capabilities().ch_limit_c == 55); });
        CHECK_FALSE(board.flash_namespace(kOriginal).contains("capChLimit"));
    });
}

TEST_CASE("without our own partition the settings of the original are read and saved, ours have their defaults") {
    for (const FlashFault fault : {FlashFault::OwnArea, FlashFault::OwnAreaMissing}) {
        CAPTURE(static_cast<int>(fault));
        run_unit(fault, [](Board& board) {
            start_settings([&](SettingsPart& part) {
                CHECK(part.is_stored());
                CHECK_FALSE(part.ours_are_stored());
                const auto heating = ot3::app::control_settings(part.values()).heating;
                CHECK(heating.mode == ot3::control::HeatingMode::Heat);
                CHECK(heating.pid_floor_c == 0.0F);

                part.values().set<Id::PidFloor>(40.0F);
                part.values().set<Id::ChMin>(41.0F);
                CHECK(part.take_changes().any);
                part.save_now();
                CHECK(ot3::app::control_settings(part.values()).heating.pid_floor_c == 40.0F);  // until the restart
                CHECK(part.values().not_stored()[ot3::settings::index_of(Id::PidFloor)]);       // and that is told
                CHECK(part.values().not_stored().count() == 1);
                CHECK(board.flash_namespace(kOriginal).contains("chMin"));
                CHECK_FALSE(board.flash_namespace(kOriginal).contains("pidFloor"));
            });
        });
    }
}

TEST_CASE("our own partition with content that cannot be used is erased, that of the original is not") {
    run_unit(FlashFault::OwnAreaUnusable, [](Board& board) {
        start_settings([&](SettingsPart& part) {
            CHECK(part.ours_are_stored());
            CHECK(ot3::app::control_settings(part.values()).heating.pid_floor_c == 0.0F);
            CHECK(ot3::app::control_settings(part.values()).heating.mode == ot3::control::HeatingMode::Heat);
            CHECK(board.flash_namespace(kOriginal).contains("chMode"));
            part.values().set<Id::PidFloor>(40.0F);
            CHECK(part.take_changes().any);
            part.save_now();
            CHECK(part.values().not_stored().none());
        });
    });
}

TEST_CASE("a reset of the settings also covers ours, a reset of Wi-Fi does not, and the record of an update stays") {
    for (const ResetKind kind : {ResetKind::Settings, ResetKind::Everything, ResetKind::Wifi}) {
        CAPTURE(static_cast<int>(kind));
        run_unit(FlashFault::None, [&](Board& board) {
            start_settings([&](SettingsPart& part) { reset_and_restart(part, kind); });
            CHECK(board.flash_namespace(kOurs).contains("holdLeft") == (kind == ResetKind::Wifi));
            CHECK(board.flash_namespace(kUpdateRecord).contains("record"));
            start_settings([&](SettingsPart& part) {
                const float floor_c = ot3::app::control_settings(part.values()).heating.pid_floor_c;
                CHECK(floor_c == (kind == ResetKind::Wifi ? 38.0F : 25.0F));  // decision 89
            });
        });
    }
}

TEST_CASE(
    "F05: that Home Assistant has the two entities of burner protection survives every reset, until it is taken back") {
    for (const FlashFault fault : {FlashFault::None, FlashFault::Init, FlashFault::Open}) {
        for (const ResetKind kind : {ResetKind::Settings, ResetKind::Everything, ResetKind::Wifi}) {
            CAPTURE(static_cast<int>(fault));
            CAPTURE(static_cast<int>(kind));
            run_unit(fault, [&](Board& board) {
                start_settings([](SettingsPart& part) {
                    CHECK_FALSE(part.burner_was_announced());
                    part.note_burner_announced(true);
                    CHECK(part.burner_was_announced());
                });
                start_settings([&](SettingsPart& part) { reset_and_restart(part, kind); });
                CHECK(board.flash_namespace(kOurs).contains("burnerTold"));
                start_settings([](SettingsPart& part) {
                    CHECK(part.burner_was_announced());
                    part.note_burner_announced(false);
                    CHECK_FALSE(part.burner_was_announced());
                });
                CHECK_FALSE(board.flash_namespace(kOurs).contains("burnerTold"));
            });
        }
    }
}

TEST_CASE("while the original's storage is closed, every reset erases ours too, but not the record of an update") {
    for (const FlashFault fault : {FlashFault::Init, FlashFault::Open}) {
        run_unit(fault, [](Board& board) {
            start_settings([](SettingsPart& part) { reset_and_restart(part, ResetKind::Settings); });
            CHECK(board.flash_namespace(kOriginal).empty());
            CHECK(board.flash_namespace(kOurs).empty());
            CHECK(board.flash_namespace(kUpdateRecord).contains("record"));
        });
    }
}

TEST_CASE("the button that only restarts erases nothing, whether the original's storage is open or not") {
    for (const FlashFault fault : {FlashFault::None, FlashFault::Init, FlashFault::Open}) {
        CAPTURE(static_cast<int>(fault));
        run_unit(fault, [](Board& board) {
            const std::size_t original = board.flash_namespace(kOriginal).size();
            const std::size_t ours = board.flash_namespace(kOurs).size();
            REQUIRE(original > 0);
            REQUIRE(ours > 0);
            start_settings([](SettingsPart& part) { reset_and_restart(part, ResetKind::RestartOnly); });
            CHECK(board.flash_namespace(kOriginal).size() >= original);  // the start may add some
            CHECK(board.flash_namespace(kOurs).size() >= ours);
        });
    }
}

TEST_CASE("whatever is wrong with our own partition: the unit starts and heats as if it were in order") {
    const auto words_with = [](FlashFault fault) {
        const auto trace = ot3::device_test::run_application(
            [&](Board& board) {
                board.connect_aht20(17.0F);
                board.connect_gt911(0x5D);
                board.flash_namespace(kOriginal)["chMode"] = kHeat;
                board.break_flash(fault);
            },
            30'000);
        CHECK(ot3::device_test::count(trace, "esp_restart") == 0);
        CHECK(ot3::device_test::count(trace, R"("nvs_flash_erase")") == 0);
        std::vector<std::uint32_t> words;
        for (const ot3::device_test::SentWord& sent : ot3::device_test::words_to_boiler(trace)) {
            words.push_back(sent.word);
        }
        return words;
    };
    const std::vector<std::uint32_t> in_order = words_with(FlashFault::None);
    CHECK(in_order.size() > 40);
    for (const FlashFault fault : {FlashFault::OwnArea, FlashFault::OwnAreaMissing, FlashFault::OwnAreaUnusable}) {
        CAPTURE(static_cast<int>(fault));
        CHECK(words_with(fault) == in_order);
    }
}
