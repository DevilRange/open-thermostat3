#pragma once

#include <cstdint>
#include <optional>

#include "bluetooth_part.h"
#include "boiler_part.h"
#include "ot3/room_side.h"
#include "plan_part.h"
#include "restart_request.h"
#include "screen_part.h"
#include "settings_mapping.h"
#include "settings_part.h"
#include "unit_side.h"

namespace ot3::device_test {

/// The unit as the network sees it, in a task of the simulated kernel. The test drives the boiler part itself. Too
/// large for a stack.
struct UnitBench {
    settings::Settings values;
    app::SettingsPart settings{values, {}};
    network::Network network;
    app::RestartRequest restart;
    app::PlanPart plan{values, settings.places(), {}};
    app::BluetoothPart bluetooth;
    app::ScreenActions actions{settings, plan, network, bluetooth, restart};
    board::I2cBus bus;
    board::StmLink stm{{}};
    std::optional<screen::Screen> pages;
    display::Display display{bus, stm, actions, {}, pages, {}};
    RoomSide room{firmware_deviations()};
    app::BoilerPart boiler;
    app::UpdatePart update;
    app::ChipRestartPart chip_restart{{}};
    app::UnitSide side{{
        .settings = &settings,
        .room = &room,
        .screen = &actions,
        .restart = &restart,
        .display = &display,
        .stm = &stm,
        .boiler = &boiler,
        .plan = &plan,
        .update = &update,
        .chip_restart = &chip_restart,
        .network = &network,
        .bluetooth = &bluetooth,
    }};
    app::BoilerInput input;  ///< what the main loop tells the boiler part besides the orders

    void start() {
        plan.start();
        side.open();
    }
    [[nodiscard]] network::Unit& unit() { return side; }

    /// New orders from the settings, and one pass of the OpenTherm task.
    app::BoilerWork::Pass main_loop_and_boiler(std::uint32_t now_ms) {
        const std::uint32_t revision = input.orders.revision + 1;
        input.orders = app::first_orders(app::control_settings(values));
        input.orders.revision = revision;
        boiler.tell(input);
        return boiler.pass(now_ms);
    }
};

}  // namespace ot3::device_test
