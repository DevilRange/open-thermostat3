#pragma once

#include <doctest/doctest.h>

#include <array>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>

#include "live_message.h"
#include "nvs_storage.h"
#include "ot3/room_side.h"
#include "settings_mapping.h"
#include "unit_side.h"

namespace ot3::device_test {

/// The unit around a boiler part, with what the page does over the WebSocket.
class PageBench {
public:
    explicit PageBench(app::BoilerPart& boiler)
        : side_({
              .settings = &settings_,
              .room = &room_,
              .screen = &actions_,
              .restart = &restart_,
              .display = &display_,
              .stm = &stm_,
              .boiler = &boiler,
              .plan = &plan_,
              .update = &update_,
              .chip_restart = &chip_restart_,
              .network = &network_,
              .bluetooth = &bluetooth_,
          }) {
        plan_.start();
        side_.open();
    }

    /// The live message without white space.
    std::string live() { return page(network::write_live_state); }
    /// The same for the answer to a question of the page.
    std::string page(void (*write)(network::JsonPrinter&, const settings::Settings&, const network::Readings&)) {
        std::array<char, 4096> buffer{};
        network::JsonPrinter json(buffer);
        json.open_object();
        with_readings([&](const network::Readings& now) { write(json, values, now); });
        json.close_object();
        REQUIRE(json.result().has_value());
        std::string text(*json.result());
        std::erase_if(text, [](unsigned char character) { return std::isspace(character) != 0; });
        return text;
    }
    /// The hot-water setpoint after the page has sent this.
    float after(std::string_view message) {
        with_readings([&](const network::Readings& now) {
            CHECK_FALSE(network::take_live_message(values, now, {}, message).has_value());
        });
        return values.get<settings::Id::DhwSp>();
    }

    network::Unit& unit() { return side_; }
    control::SettingsPass& sensors() { return room_.sensors(); }
    app::SettingsPart& settings_part() { return settings_; }
    /// "Reset" or "Keep" after a visit to the original.
    bool answer_own_settings(bool reset) {
        bool result = false;
        network::Unit& unit = side_;
        CHECK(unit.in_main_loop([&](network::MainLoop& main) { result = main.answer_own_settings(reset); }));
        return result;
    }

    settings::Settings values;

private:
    template <typename Job>
    void with_readings(Job job) {
        network::Unit& unit = side_;
        CHECK(unit.in_main_loop([&](network::MainLoop& main) {
            network::Readings readings;
            main.read(readings);
            readings.wifi.is_kept = true;  // filled by the network, which is not here
            job(readings);
        }));
    }

    std::array<char, app::NvsStorage::kTextBufferBytes> text_{};
    app::SettingsPart settings_{values, text_};
    network::Network network_;
    app::RestartRequest restart_;
    app::PlanPart plan_{values, settings_.places(), {}};
    app::BluetoothPart bluetooth_;
    app::ScreenActions actions_{settings_, plan_, network_, bluetooth_, restart_};
    board::I2cBus bus_;
    board::StmLink stm_{{}};
    std::optional<screen::Screen> pages_;
    display::Display display_{bus_, stm_, actions_, {}, pages_, {}};
    RoomSide room_{firmware_deviations()};
    app::UpdatePart update_;
    app::ChipRestartPart chip_restart_{{}};
    app::UnitSide side_;
};

}  // namespace ot3::device_test
