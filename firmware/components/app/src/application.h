#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string_view>

#include "bluetooth_part.h"
#include "boiler_part.h"
#include "boiler_task.h"
#include "builtin_sensor_driver.h"
#include "burner_log.h"
#include "change_log.h"
#include "chip_restart_part.h"
#include "console.h"
#include "learned_settings.h"
#include "ot3/app/application.h"
#include "ot3/board/i2c_bus.h"
#include "ot3/board/stm_link.h"
#include "ot3/display/display.h"
#include "ot3/network/network.h"
#include "ot3/room_side.h"
#include "ot3/trouble.h"
#include "plan_part.h"
#include "reserved_memory.h"
#include "restart_request.h"
#include "screen_part.h"
#include "settings_part.h"
#include "system_services.h"
#include "time_service.h"
#include "unit_side.h"
#include "update_part.h"

namespace ot3::app {

/// All parts of the application and how they work together. Lives for ever.
class Application : private board::Pinned {
public:
    explicit Application(const Variant& variant);

    /// In the order of specs/05e, section 3. Ends when display and OpenTherm task are ready.
    void start();
    /// One pass of the main loop, without the pause between passes.
    void pass();

private:
    void start_interrupt_service();
    void start_display();
    void start_boiler();
    void start_link_first();
    void note_restart();
    void wait_until_ready();

    void restart_if_due(std::uint32_t now_ms);
    void ask_stm_for_status();
    void serve_stm(std::uint32_t now_ms);
    void watch_stm(std::uint32_t now_ms);
    void run_room(std::uint32_t now_ms);
    /// Without the next point, which belongs to the main loop: the start of the display calls this as well, maybe while
    /// PlanPart::start() runs. So it may only ask the plan whether it is there and what is not stored.
    [[nodiscard]] screen::View& view(const network::Status& network);
    [[nodiscard]] std::string_view trouble(const network::Status& network);

    SettingsPart settings_;
    TimeService time_;
    network::Network network_;
    UpdatePart update_;
    RestartRequest restart_;
    PlanPart plan_;
    PowerManagement power_;

    board::I2cBus i2c_;
    BuiltinSensorDriver builtin_sensor_;
    board::StmLink stm_;
    BoilerPart boiler_part_;
    LearnedSettings learned_settings_;
    BoilerTask boiler_;
    BluetoothPart bluetooth_;
    ChipRestartPart chip_restart_;
    ScreenActions screen_actions_;
    display::Display display_;
    std::atomic<bool> interrupts_ready_ = false;
    std::atomic<bool> settings_loaded_ = false;
    std::atomic<bool> display_ready_ = false;
    RoomSide room_;
    link::CapabilityRecord capabilities_;  // as they were stored last
    UnitSide unit_;
    Console console_;
    std::optional<std::uint32_t> stm_asked_at_start_;  // StmLink::program_starts() at the last status request
    ChangeLog change_log_;
    std::array<char, TimeService::kTextSize> local_time_{};  // the text in the last View, and that of the trouble
    TroubleLine shown_trouble_;
    control::BurnerReport& burner_report_ = reserved::shown_burner_report();  // the same in the whole pass
    BurnerLog burner_log_;
};

}  // namespace ot3::app
