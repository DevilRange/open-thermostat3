#pragma once

#include <array>
#include <bitset>
#include <optional>

#include "bluetooth_part.h"
#include "boiler_part.h"
#include "chip_restart_part.h"
#include "job_desk.h"
#include "ot3/board/pinned.h"
#include "ot3/board/stm_link.h"
#include "ot3/board/time.h"
#include "ot3/display/display.h"
#include "ot3/mqtt_burner.h"
#include "ot3/network/network.h"
#include "ot3/network/unit.h"
#include "ot3/room_side.h"
#include "ot3/sensors_ble_statistics.h"
#include "ot3/settings.h"
#include "ot3/settings_pass.h"
#include "plan_part.h"
#include "restart_request.h"
#include "screen_part.h"
#include "settings_part.h"
#include "shared.h"
#include "time_service.h"
#include "update_part.h"

namespace ot3::app {

/// The application as the network sees it: does its jobs in the main loop and gives it a copy of the present state.
class UnitSide final : public network::Unit, private network::MainLoop, private board::Pinned {
public:
    /// All of them; they live for ever.
    struct Parts {
        SettingsPart* settings;
        RoomSide* room;
        ScreenActions* screen;
        RestartRequest* restart;
        display::Display* display;
        board::StmLink* stm;
        BoilerPart* boiler;
        PlanPart* plan;
        UpdatePart* update;
        const ChipRestartPart* chip_restart;
        const network::Network* network;
        BluetoothPart* bluetooth;
    };
    explicit UnitSide(const Parts& parts)
        : settings_(*parts.settings),
          room_(*parts.room),
          sensors_(room_.sensors()),
          screen_(*parts.screen),
          restart_(*parts.restart),
          display_(*parts.display),
          stm_(*parts.stm),
          boiler_(*parts.boiler),
          plan_(*parts.plan),
          update_(*parts.update),
          chip_restart_(*parts.chip_restart),
          network_(*parts.network),
          bluetooth_(*parts.bluetooth) {}

    /// For the console, which is part of the main loop itself.
    [[nodiscard]] network::MainLoop& main_loop() { return *this; }
    /// By the task of the main loop, before the network starts and after the settings were loaded.
    void open();
    /// In every pass of the main loop, before the changed settings are taken over: does a job that waits, and collects
    /// words for the broker's log or not, as the setting of this moment wants it.
    void work();
    /// In every pass, unless an update needs the flash: stores that the broker has the sensors of burner protection, or
    /// that they are gone. If it cannot be stored, they are not announced, and it is tried again after 10 minutes.
    void save_burner_mark(std::uint32_t now_ms);
    /// The STM32 was asked for its status right now. What it said before does not count any more.
    void note_chip_asked();
    /// At the end of every pass.
    void publish(const network::Facts& facts) { facts_.set(facts); }

    [[nodiscard]] network::Facts facts() const override { return facts_.get(); }
    [[nodiscard]] network::Storage storage() const override { return settings_.storage(); }
    [[nodiscard]] network::StmUpdate update_stm32(std::span<const std::uint8_t> program) override;
    [[nodiscard]] update::UpdateLock& update_lock() override { return update_.lock(); }

protected:
    [[nodiscard]] bool carry_out(Call call, void* job) override;

private:
    [[nodiscard]] settings::Settings& settings() override { return settings_.values(); }
    [[nodiscard]] control::SettingsPass& sensors() override { return sensors_; }
    void ask_display(network::DisplayWish wish) override;
    void restart(std::uint32_t after_ms) override;
    void reset(network::Reset what) override;
    [[nodiscard]] std::uint32_t now_ms() override { return board::now_ms(); }
    void read(network::Readings& target) override;
    [[nodiscard]] network::MqttReadings read_mqtt();  ///< for the web page
    [[nodiscard]] std::optional<network::NextPointReadings> read_next_point();
    [[nodiscard]] std::optional<network::ChipReadings> read_chip() const;
    void read_bluetooth(network::Readings& target);
    [[nodiscard]] bool set_integral(float value) override;
    void set_room_setpoint(float value_c) override;
    [[nodiscard]] settings::Refusal hold(const schedule::HoldRequest& wanted) override;
    [[nodiscard]] bool act_on_hybrid(network::HybridAction action) override;
    [[nodiscard]] bool answer_own_settings(bool reset) override;
    [[nodiscard]] std::bitset<settings::kCount> still_back_in_use() const;
    [[nodiscard]] bool own_settings_are_stored() override { return settings_.ours_are_stored(); }
    [[nodiscard]] bool start_bluetooth_scan() override;
    void read(mqtt::LiveValues& target) override;
    void burner_sensors_are_gone() override;
    void take_integral_message(std::string_view text) override;
    [[nodiscard]] std::string_view integral_to_send(std::span<char> buffer) override;
    [[nodiscard]] std::span<const link::TrafficEntry> traffic_log() override;
    void drop_traffic_log(std::size_t entries) override;
    [[nodiscard]] bool burner_mark();

    SettingsPart& settings_;
    RoomSide& room_;
    control::SettingsPass& sensors_;
    ScreenActions& screen_;
    RestartRequest& restart_;
    display::Display& display_;
    board::StmLink& stm_;
    BoilerPart& boiler_;
    PlanPart& plan_;
    UpdatePart& update_;
    const ChipRestartPart& chip_restart_;
    const network::Network& network_;
    BluetoothPart& bluetooth_;
    JobDesk desk_;
    std::bitset<settings::kCount> back_in_use_;  ///< settings that came back into use with this start
    Shared<network::Facts> facts_;
    std::array<char, TimeService::kTextSize> local_time_{};  // texts in the last Readings
    std::array<char, TimeService::kTextSize> next_point_time_{};
    std::optional<link::StatisticsText> error_statistics_;
    std::optional<network::SensorTopics> sensor_topics_;
    mqtt::BurnerClock burner_clock_;
    std::optional<bool> burner_mark_;  // as stored; nothing until the client has asked for its values
    bool wanted_burner_mark_ = false;
    std::optional<std::uint32_t> burner_mark_tried_ms_;  // only after a failure
    sensors::LossText bluetooth_loss_{sensors::ReceptionStatistics{}};
    link::CapabilityMap abilities_{firmware_deviations().no_quarantine_for_steady_values};
};

}  // namespace ot3::app
