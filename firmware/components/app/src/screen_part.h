#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "bluetooth_part.h"
#include "boiler_part.h"
#include "ot3/board/pinned.h"
#include "ot3/burner_report.h"
#include "ot3/network/network.h"
#include "ot3/orders.h"
#include "ot3/screen/actions.h"
#include "ot3/screen/view.h"
#include "ot3/settings.h"
#include "ot3/trouble.h"
#include "plan_part.h"
#include "restart_request.h"
#include "screen_schedule.h"
#include "settings_part.h"

namespace ot3::app {

/// What the user does at the screen changes settings (specs/05d). Runs in the main loop.
class ScreenActions final : public screen::Actions, private board::Pinned {
public:
    ScreenActions(SettingsPart& settings, PlanPart& plan, network::Network& network, BluetoothPart& bluetooth,
                  RestartRequest& restart);

    void set_heating_mode(screen::HeatingMode mode) override;
    void set_room_target(float target_c) override;
    void set_flow_target(float target_c) override { settings_.set<settings::Id::ManualSetpoint>(target_c); }
    void set_water_on(bool on) override;
    void set_water_target(float target_c) override { settings_.set<settings::Id::DhwSp>(target_c); }

    void set_sensor_source(screen::SensorSource source) override;
    void set_bluetooth_sensor(std::string_view address) override;
    void set_schedule_on(bool on) override { settings_.set<settings::Id::ScheduleEn>(on); }
    void set_sleep_allowed(bool allowed) override { settings_.set<settings::Id::SleepDisable>(!allowed); }
    void set_brightness(std::uint8_t value) override { settings_.set<settings::Id::DispActBright>(value); }
    void set_dimmed_brightness(std::uint8_t value) override { settings_.set<settings::Id::DispDimBright>(value); }
    void set_dim_time(std::uint8_t seconds) override { settings_.set<settings::Id::DispDimTout>(seconds); }
    void set_off_time(std::uint8_t seconds) override { settings_.set<settings::Id::DispOffTout>(seconds); }
    void preview_dimmed_brightness(bool on) override { previews_dimmed_ = on; }
    /// Erases everything if the settings could not be opened, whatever `kind` says: nothing less helps then.
    void reset(screen::ResetKind kind) override;

    void start_wifi_scan() override { network_.start_scan(); }
    void set_wifi(std::string_view name, std::string_view password) override { network_.set_wifi(name, password); }
    /// The page has drawn its message already.
    void restart() override;

    [[nodiscard]] bool start_bluetooth_scan() override;

    void delete_schedule_point(screen::Weekday day, std::size_t index) override { schedule_.remove(day, index); }
    [[nodiscard]] bool add_schedule_point(const screen::NewSchedulePoint& point) override {
        return schedule_.add(point);
    }
    /// See ScreenSchedule.
    void show_schedule(screen::View& view) { schedule_.show(view); }
    void show_next_point(screen::View& view) { schedule_.show_next_point(view); }

    [[nodiscard]] bool previews_dimmed() const { return previews_dimmed_; }

private:
    settings::Settings& settings_;
    SettingsPart& storage_;
    PlanPart& plan_;
    network::Network& network_;
    BluetoothPart& bluetooth_;
    RestartRequest& restart_;
    ScreenSchedule schedule_;
    bool previews_dimmed_ = false;
};

/// What the pages show, without the values of the boiler and the points of the schedule. Targets that the dial cannot
/// show are only shown at its end: nothing but a touch stores one (docs/design-decisions.md, 20).
[[nodiscard]] screen::View screen_view(const settings::Settings& settings, const control::Orders& orders,
                                       const network::Status& network);
/// Adds them (specs/05d, sections 5 and 6).
void show_boiler(screen::View& view, const settings::Settings& settings, const BoilerState& boiler,
                 std::uint32_t now_ms);
/// SystemView::trouble: the first trouble in the words of the web page, and before MQTT those of ours. Whether the
/// built-in sensor stands in is taken from the orders.
[[nodiscard]] TroubleLine screen_trouble(const BoilerState& boiler, const control::Orders& orders,
                                         const network::Status& network, OwnTroubleSigns ours, std::uint32_t now_ms);
/// What the heating page says about the burner protection (F05), in the words and minutes of the report.
[[nodiscard]] screen::PauseView shown_pause(const control::BurnerReport& report);

}  // namespace ot3::app
