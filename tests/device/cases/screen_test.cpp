// What the user does at the screen, and what the screen gets to show.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "ot3/board/time.h"
#include "screen_part.h"
#include "settings_mapping.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::app::screen_view;
using ot3::app::ScreenActions;
using ot3::settings::Id;
using ot3::settings::Settings;
namespace screen = ot3::screen;

/// For the storage of the holds.
struct Unit {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel{trace};
    ot3::sim::Board board{kernel};
};

struct Rig {
    Settings settings;
    ot3::app::SettingsPart part{settings, {}};
    ot3::app::RestartRequest restart;
    ot3::network::Network network;
    ot3::app::PlanPart plan{settings, part.places(), {}};
    ot3::app::BluetoothPart bluetooth;
    ScreenActions actions{part, plan, network, bluetooth, restart};
    Rig() { plan.start(); }
};

screen::View with_boiler(const Settings& settings, const ot3::app::BoilerState& boiler) {
    screen::View view = screen_view(settings, {}, {});
    ot3::app::show_boiler(view, settings, boiler, 0);
    return view;
}

}  // namespace

TEST_CASE("what the user chooses is in the very next picture") {
    const Unit unit;
    Rig rig;
    auto& [settings, part, restart, network, plan, bluetooth, actions] = rig;
    actions.set_heating_mode(screen::HeatingMode::Heat);
    actions.set_room_target(19.5F);
    actions.set_flow_target(42.0F);
    actions.set_water_target(48.0F);
    actions.set_water_on(false);
    const screen::View view = screen_view(settings, {}, {});
    CHECK(view.heating.mode == screen::HeatingMode::Heat);
    CHECK(view.heating.room_target_c == 19.5F);
    CHECK(view.heating.flow_target_c == 42.0F);
    CHECK(view.water.target_c == 48.0F);
    CHECK(view.water.target_min_c == 30.0F);
    CHECK(view.water.target_max_c == 80.0F);
    CHECK_FALSE(view.water.is_on);
    actions.set_water_on(true);
    CHECK(settings.get<Id::DhwMode>() == std::string_view("water"));
    for (const auto mode : {screen::HeatingMode::Off, screen::HeatingMode::Cool, screen::HeatingMode::Manual}) {
        actions.set_heating_mode(mode);
        CHECK(screen_view(settings, {}, {}).heating.mode == mode);
    }
}

TEST_CASE("temperatures of the boiler: unknown before its first answer (decision 83) and when it says so (B80)") {
    const Settings settings;
    ot3::app::BoilerState boiler;
    screen::View view = with_boiler(settings, boiler);
    CHECK(std::isnan(view.heating.flow_c));
    CHECK(std::isnan(view.water.temperature_c));
    boiler.model.flow_c = {.value = 46.5F, .state = ot3::link::ValueState::Valid};
    boiler.model.dhw_c = {.value = 48.25F, .state = ot3::link::ValueState::Valid};
    view = with_boiler(settings, boiler);
    CHECK(view.heating.flow_c == 46.5F);
    CHECK(view.water.temperature_c == 48.25F);
    boiler.model.flow_c.state = ot3::link::ValueState::NoValue;
    boiler.model.dhw_c.state = ot3::link::ValueState::NoValue;
    view = with_boiler(settings, boiler);
    CHECK(std::isnan(view.heating.flow_c));
    CHECK(std::isnan(view.water.temperature_c));
}

TEST_CASE("the room temperature is unknown until the sensor has given one") {
    const Settings settings;
    ot3::control::Orders orders;
    CHECK(std::isnan(screen_view(settings, orders, {}).heating.room_c));
    CHECK_FALSE(screen_view(settings, orders, {}).room_sensor.works);
    orders.room.valid = true;
    orders.room.raw_c = 20.5F;
    CHECK_FALSE(screen_view(settings, orders, {}).room_sensor.works);  // of a source that was chosen before
    orders.room.ready = true;
    CHECK(screen_view(settings, orders, {}).heating.room_c == 20.5F);
    CHECK(screen_view(settings, orders, {}).room_sensor.works);
    orders.room.failed = true;
    CHECK_FALSE(screen_view(settings, orders, {}).room_sensor.works);
}

TEST_CASE("the screen learns that the built-in sensor stands in for the chosen one (F01)") {
    const Settings settings;
    ot3::control::Orders orders;
    orders.room.valid = true;
    orders.room.ready = true;
    CHECK_FALSE(screen_view(settings, orders, {}).room_sensor.on_fallback);
    orders.room_fallback.active = true;
    const auto sensor = screen_view(settings, orders, {}).room_sensor;
    CHECK(sensor.on_fallback);
    CHECK(sensor.works);  // the built-in one does
}

TEST_CASE("CH max limits the target of the mode manual; without it the boiler's usual limit does") {
    Settings settings;
    CHECK(screen_view(settings, {}, {}).heating.flow_target_max_c == 80.0F);
    settings.set<Id::ChLimit>(56.0F);
    CHECK(screen_view(settings, {}, {}).heating.flow_target_max_c == 56.0F);
}

TEST_CASE("sensor, sleep and brightness are stored as the original stores them") {
    const Unit unit;
    Rig rig;
    auto& [settings, part, restart, network, plan, bluetooth, actions] = rig;
    const std::pair<screen::SensorSource, int> sources[] = {{screen::SensorSource::Mqtt, 1},
                                                            {screen::SensorSource::Bluetooth, 2},
                                                            {screen::SensorSource::External, 3},
                                                            {screen::SensorSource::BuiltIn, 0}};
    for (const auto& [source, number] : sources) {
        actions.set_sensor_source(source);
        CHECK(settings.get<Id::TempSource>() == number);
        CHECK(screen_view(settings, {}, {}).room_sensor.source == source);
    }
    actions.set_bluetooth_sensor("a4:c1:38:00:00:01");
    actions.set_sleep_allowed(false);
    actions.set_brightness(90);
    actions.set_dimmed_brightness(20);
    actions.set_dim_time(0);
    actions.set_off_time(255);
    actions.set_schedule_on(true);
    const screen::View view = screen_view(settings, {}, {});
    CHECK(view.bluetooth.stored_address == "a4:c1:38:00:00:01");
    CHECK_FALSE(view.system.may_sleep);
    CHECK(settings.get<Id::SleepDisable>());
    CHECK(view.display.brightness == 90);
    CHECK(view.display.dimmed_brightness == 20);
    CHECK(view.display.dim_after_s == 0);
    CHECK(view.display.off_after_s == 255);
    CHECK(view.schedule.is_on);
}

TEST_CASE("a flow target from elsewhere is shown within the limits of the dial and stays stored as it is (B86)") {
    Settings settings;
    const auto shown = [&](float flow_c) {
        settings.set<Id::ManualSetpoint>(flow_c);
        const float shown_c = screen_view(settings, {}, {}).heating.flow_target_c;
        CHECK((settings.get<Id::ManualSetpoint>() == flow_c || std::isnan(flow_c)));
        return shown_c;
    };
    CHECK(shown(41.7F) == 41.7F);
    CHECK(shown(95.0F) == 95.0F);
    CHECK(shown(101.0F) == 100.0F);
    CHECK(shown(0.0F) == 10.0F);
    CHECK(shown(std::nanf("")) == 10.0F);
    settings.set<Id::ChLimit>(45.0F);
    CHECK(shown(65.0F) == 45.0F);
    settings.set<Id::ChLimit>(90.0F);  // above what a boiler allows as long as it has not answered
    CHECK(shown(85.0F) == 85.0F);
}

TEST_CASE("limits of the room target that are stored the wrong way round still leave a dial between them") {
    Settings settings;
    settings.set<Id::RoomSpMin>(25);
    settings.set<Id::RoomSpMax>(18);
    const screen::HeatingView heating = screen_view(settings, {}, {}).heating;
    CHECK(heating.room_target_min_c == 18.0F);
    CHECK(heating.room_target_max_c == 25.0F);
    CHECK(heating.room_target_c == 21.0F);
}

TEST_CASE("a room target outside of the limits is used and shown within them and stays stored as it is") {
    Settings settings;
    settings.set<Id::RoomSp>(35.0F);
    CHECK(ot3::app::control_settings(settings).heating.room_setpoint_c == 30.0F);
    CHECK(screen_view(settings, {}, {}).heating.room_target_c == 30.0F);
    CHECK(settings.get<Id::RoomSp>() == 35.0F);
}

TEST_CASE("a restart is asked for with its message on the screen for 3 s") {
    ot3::app::RestartRequest restart;
    CHECK_FALSE(restart.is_due(0xFFFFFFFFU));
    restart.ask(0xFFFFFF00U, 3'000);
    CHECK_FALSE(restart.is_due(0xFFFFFF00U + 2'999U));
    CHECK(restart.is_due(0xFFFFFF00U + 3'000U));
}

TEST_CASE("the screen shows what the network reports") {
    const Settings settings;
    const std::string_view names[] = {"home", "neighbour"};
    ot3::network::Status network;
    CHECK(screen_view(settings, {}, network).network.stored_name == "");
    CHECK(screen_view(settings, {}, network).wifi.scan == screen::WifiScan::None);
    network.station_address = "192.168.1.5";
    network.stored_name = std::nullopt;
    network.scan = ot3::network::Status::Scan::Running;
    CHECK(screen_view(settings, {}, network).wifi.scan == screen::WifiScan::Running);
    network.scan = ot3::network::Status::Scan::Done;
    network.found = names;
    const screen::View view = screen_view(settings, {}, network);
    CHECK(view.network.station_address == "192.168.1.5");
    CHECK(view.network.setup_address.empty());
    CHECK_FALSE(view.network.stored_name.has_value());
    CHECK(view.wifi.scan == screen::WifiScan::Done);
    CHECK(view.wifi.found.size() == 2);
}

TEST_CASE("the screen is told why there is no WiFi, and whether the entered network is stored") {
    using ot3::network::WifiTrouble;
    using Keeping = ot3::network::Status::Keeping;
    const Settings settings;
    ot3::network::Status network;
    const auto shown = [&] { return screen_view(settings, {}, network).wifi; };
    CHECK(shown().trouble == screen::WifiTrouble::None);
    CHECK(shown().keeping == screen::WifiKeeping::Stored);
    network.trouble = WifiTrouble::NotFound;
    network.keeping = Keeping::Storing;
    CHECK(shown().trouble == screen::WifiTrouble::NotFound);
    CHECK(shown().keeping == screen::WifiKeeping::Storing);
    network.trouble = WifiTrouble::CheckPassword;
    network.keeping = Keeping::Failed;
    CHECK(shown().trouble == screen::WifiTrouble::CheckPassword);
    CHECK(shown().keeping == screen::WifiKeeping::Failed);
}

TEST_CASE("a new WiFi network alone asks for no restart; the page does, once it is stored") {
    const Unit unit;
    Rig rig;
    rig.actions.set_wifi("home", "secret");
    constexpr std::uint32_t kLater = 60'000;
    CHECK_FALSE(rig.restart.is_due(ot3::board::now_ms() + kLater));
    rig.actions.restart();
    CHECK_FALSE(rig.restart.is_due(ot3::board::now_ms() + 2'999));
    CHECK(rig.restart.is_due(ot3::board::now_ms() + 3'000));
}

// Expected: specs/05d-screen-design.md, "Status line", and for the hot water the rule of the web page (B114).
TEST_CASE("what is done now comes from the boiler and the mode") {
    const Unit unit;
    struct Case {
        std::string_view mode;
        bool heats, flame, cools, asked_to_cool;
        std::string_view shown;
    };
    constexpr std::array kCases = {
        Case{"off", true, true, true, true, "off"},          Case{"heat", true, true, false, false, "heating"},
        Case{"heat", true, false, false, false, "idle"},     Case{"heat", false, true, true, true, "idle"},
        Case{"manual", true, true, false, false, "heating"}, Case{"manual", true, false, false, false, "idle"},
        Case{"cool", true, true, false, false, "idle"},      Case{"cool", false, false, true, false, "cooling"},
        Case{"cool", false, false, false, true, "cooling"},
    };
    for (const Case& now : kCases) {
        CAPTURE(now.mode);
        Settings settings;
        REQUIRE(settings.set(Id::ChMode, now.mode));
        ot3::app::BoilerState boiler;
        boiler.model.ch_active = now.heats;
        boiler.model.flame = now.flame;
        boiler.model.cooling_active = now.cools;
        boiler.requests.cooling = now.asked_to_cool;
        CHECK(with_boiler(settings, boiler).boiler.activity == now.shown);
    }
    for (const std::string_view mode : {"water", "off"}) {
        Settings settings;
        REQUIRE(settings.set(Id::DhwMode, mode));
        ot3::app::BoilerState boiler;
        CHECK_FALSE(with_boiler(settings, boiler).water.is_heating);
        boiler.model.dhw_active = true;
        CHECK(with_boiler(settings, boiler).water.is_heating == (mode == "water"));
    }
}

TEST_CASE("the screen tells the first trouble, from the boiler, the room sensor, the unit itself and the broker") {
    const Unit unit;
    ot3::app::BoilerState boiler;
    boiler.model.fault = true;
    boiler.model.diagnostic = true;
    boiler.model.oem_fault = 133;
    boiler.model.fault_flags = 0x05;
    boiler.presence.emplace(0U, true);
    ot3::control::Orders orders;
    ot3::network::Status network;
    network.mqtt_in_use = true;
    network.mqtt_error = "refused";
    ot3::OwnTroubleSigns ours = ot3::kNoOwnTrouble;
    ours.storage_failed = true;
    const auto line = [&](std::uint32_t now_ms) {
        return std::string(ot3::app::screen_trouble(boiler, orders, network, ours, now_ms).text());
    };
    CHECK(line(60'001) == "OT conn loss");
    CHECK(line(60'000) == "Boiler error 133 (service required, low water pressure)");
    boiler.model.fault = false;
    CHECK(line(60'000) == "Boiler service");
    boiler.model.diagnostic = false;
    CHECK(line(60'000) == "Sensor error");  // no value so far
    orders.room.valid = true;
    CHECK(line(60'000) == "Sensor error");  // only one of the source that was chosen before
    orders.room.ready = true;
    orders.room.failed = true;
    CHECK(line(60'000) == "Sensor error");
    orders.room.failed = false;
    CHECK(line(60'000) == "Storage error");
    ours.storage_failed = false;
    CHECK(line(60'000) == "MQTT error: refused");
    network.mqtt_connected = true;
    CHECK(line(60'000).empty());
}
