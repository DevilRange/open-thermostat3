// The PID's start values in the device program: a blank storage, faults of the flash, both ways to reset
// (docs/design-decisions.md, 89).
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <functional>
#include <string>

#include "bluetooth_part.h"
#include "nvs_storage.h"
#include "ot3/network/network.h"
#include "scenarios.h"
#include "screen_part.h"
#include "settings_mapping.h"
#include "settings_part.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "typed_setting.h"

namespace {

using ot3::app::NvsStorage;
using ot3::app::SettingsPart;
using ot3::settings::Id;
using ot3::settings::Settings;
using ot3::sim::Board;
using ot3::sim::FlashEntry;
using ot3::sim::FlashFault;

const std::string kOriginal = "ot-thermostat";
const std::string kOurs = "nvs1/ot3";
const FlashEntry kHeat{.type = 's', .content = {'h', 'e', 'a', 't', 0}};

/// Runs `body` as the main task of a unit with an empty storage.
void run_unit(const std::function<void(Board&)>& body) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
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
    part.save_now();
}

bool has_pid(SettingsPart& part, float kp, float ki, float floor_c) {
    const auto heating = ot3::app::control_settings(part.values()).heating;
    return heating.pid.kp == kp && heating.pid.ki == ki && heating.pid_floor_c == floor_c;
}
bool is_as_new(SettingsPart& part) {
    return has_pid(part, 20.0F, 0.005F, 25.0F);
}
bool is_as_original(SettingsPart& part) {
    return has_pid(part, 30.0F, 0.01F, 0.0F);
}

/// "ot-thermostat" without what every first start stores there.
Board::Namespace stored(Board& board) {
    Board::Namespace entries = board.flash_namespace(kOriginal);
    entries.erase("mqttIdTopics");
    return entries;
}

bool same(const Board::Namespace& one, const Board::Namespace& other) {
    return std::ranges::equal(one, other, [](const auto& a, const auto& b) {
        return a.first == b.first && a.second.type == b.second.type && a.second.content == b.second.content;
    });
}

}  // namespace

TEST_CASE("a blank storage gets the start values of the PID, and the second start writes nothing") {
    run_unit([](Board& board) {
        start_settings([](SettingsPart& part) { CHECK(is_as_new(part)); });
        const Board::Namespace original = board.flash_namespace(kOriginal);
        const Board::Namespace ours = board.flash_namespace(kOurs);
        CHECK(stored(board).size() == 2);
        CHECK(ours.size() == 1);
        start_settings([](SettingsPart& part) {
            CHECK(is_as_new(part));
            CHECK(part.values().unsaved().none());
        });
        CHECK(same(board.flash_namespace(kOriginal), original));
        CHECK(same(board.flash_namespace(kOurs), ours));
    });
}

TEST_CASE("a flash that cannot be read is not a thermostat that has never heated: nothing changes, also afterwards") {
    run_unit([](Board& board) {
        board.flash_namespace(kOriginal)["chMode"] = kHeat;
        board.break_flash(FlashFault::Read);
        start_settings([](SettingsPart& part) {
            CHECK(part.is_stored());
            CHECK(is_as_original(part));
        });
        CHECK(stored(board).size() == 1);
        CHECK(board.flash_namespace(kOurs).empty());
        board.break_flash(FlashFault::None);
        start_settings([](SettingsPart& part) { CHECK(is_as_original(part)); });
        CHECK(stored(board).size() == 1);
    });
}

TEST_CASE("without our own area nothing of the start values is stored, the next good start gives all three") {
    for (const FlashFault fault : {FlashFault::OwnArea, FlashFault::OwnAreaMissing, FlashFault::Open}) {
        CAPTURE(static_cast<int>(fault));
        run_unit([&](Board& board) {
            board.break_flash(fault);
            start_settings([](SettingsPart& part) { CHECK(is_as_original(part)); });
            CHECK(stored(board).empty());
            CHECK(board.flash_namespace(kOurs).empty());
            board.break_flash(FlashFault::None);
            start_settings([](SettingsPart& part) { CHECK(is_as_new(part)); });
        });
    }
}

TEST_CASE("a reset on the screen gives the start values, the button that only restarts leaves everything") {
    using ot3::screen::ResetKind;
    for (const ResetKind kind : {ResetKind::Everything, ResetKind::Settings, ResetKind::Wifi, ResetKind::RestartOnly}) {
        CAPTURE(static_cast<int>(kind));
        const bool resets = kind == ResetKind::Everything || kind == ResetKind::Settings;
        run_unit([&](Board& board) {
            board.flash_namespace(kOriginal)["chMode"] = kHeat;
            start_settings([&](SettingsPart& part) {
                part.values().set<Id::PidKp>(12.0F);
                part.values().set<Id::PidFloor>(38.0F);
                part.save_now();
                ot3::app::RestartRequest restart;
                ot3::network::Network network;
                ot3::app::PlanPart plan(part.values(), part.places(), {});
                ot3::app::BluetoothPart bluetooth;
                ot3::app::ScreenActions(part, plan, network, bluetooth, restart).reset(kind);
            });
            start_settings([&](SettingsPart& part) {
                CHECK(resets == is_as_new(part));
                CHECK((resets || has_pid(part, 12.0F, 0.01F, 38.0F)));
            });
        });
    }
}

TEST_CASE("a reset without our own area leaves the values of the original") {
    run_unit([](Board& board) {
        board.flash_namespace(kOriginal)["chMode"] = kHeat;
        board.break_flash(FlashFault::OwnArea);
        start_settings([](SettingsPart& part) {
            part.reset();
            CHECK(is_as_original(part));
        });
    });
}

TEST_CASE("a setting typed on the console leaves the PID floor alone") {
    run_unit([](Board& /*board*/) {
        start_settings([](SettingsPart& part) {
            CHECK(ot3::app::store_typed(part.values(), Id::PidKp, "15"));
            CHECK(ot3::app::store_typed(part.values(), Id::PidKi, "0.004"));
            CHECK(has_pid(part, 15.0F, 0.004F, 25.0F));
        });
    });
}
