#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>

#include "ot3/hold.h"
#include "ot3/mqtt_live.h"
#include "ot3/network/readings.h"
#include "ot3/orders.h"
#include "ot3/ot_traffic.h"
#include "ot3/settings.h"
#include "ot3/settings_pass.h"
#include "ot3/settings_refusal.h"
#include "ot3/update/update_lock.h"

/// What the network (Wi-Fi, web server, MQTT) may ask of the rest of the unit and read from it. The application
/// implements it; the network knows nothing else of the application.
///
/// Settings, sensors, display and restart belong to the main loop, and no other task touches them. A task of the
/// network that wants to change or look something up there gives in_main_loop() a function, for example one that hands
/// MainLoop::settings() and the body of a request to settings::save_member_id() and keeps its answer. If in_main_loop()
/// returns false, nothing was changed; a web request is then to be answered with 503.
///
/// No function has a default body: a part that is missing must not look like one that works.
namespace ot3::network {

enum class Reset : std::uint8_t { Everything, Wifi, Settings };
enum class DisplayWish : std::uint8_t { On, Dim, Off };

/// `/algo-action` (spec 04b, 4.7).
enum class HybridAction : std::uint8_t {
    Calibrate,
    Cancel,  ///< ends the calibration
    ForgetLearned,
    HeatWater,  ///< 60 degrees for 60 minutes, against legionella
};

/// The rest of the unit, for the time of a job. Not to be kept.
class MainLoop {
public:
    MainLoop(const MainLoop&) = delete;
    MainLoop(MainLoop&&) = delete;
    MainLoop& operator=(const MainLoop&) = delete;
    MainLoop& operator=(MainLoop&&) = delete;

    /// Changes act in the same pass and are saved after 5 s. The targets are kept within their limits by the
    /// application (decision 20).
    [[nodiscard]] virtual settings::Settings& settings() = 0;
    /// A new target for the room from outside, already within its limits: RoomSchedule::set_setpoint(). Not directly
    /// into the settings, because the schedule first has to apply what is due (B159).
    virtual void set_room_setpoint(float value_c) = 0;
    /// Takes the values that come from outside, such as pushed_room() and pushed_outside().
    [[nodiscard]] virtual control::SettingsPass& sensors() = 0;
    virtual void ask_display(DisplayWish wish) = 0;
    /// Saves the settings and restarts, `after_ms` from now, so that an answer still gets out. Waits for the end of an
    /// update of the STM32.
    virtual void restart(std::uint32_t after_ms) = 0;
    /// Puts the defaults in place and restarts after 3 s, as the page "Reset" of the screen does.
    virtual void reset(Reset what) = 0;

    /// The time of this pass, as the sensors want it.
    [[nodiscard]] virtual std::uint32_t now_ms() = 0;
    /// Fills in the values for the answers of the web server. What is left alone counts as not known.
    virtual void read(Readings& target) = 0;

    // What returns false has not been done, and the page says so. Nothing here may return true without an effect.

    /// `pidIntegral` of `/save-config`: goes to the PID or to the trim of Hybrid (spec 03a, 4.5). False if the control
    /// cannot take it.
    [[nodiscard]] virtual bool set_integral(float value) = 0;
    /// Boost, away and vacation (spec 03b, 4.5), see schedule::Hold::request().
    [[nodiscard]] virtual settings::Refusal hold(const schedule::HoldRequest& wanted) = 0;
    /// The user has seen which settings of ours act again (docs/features/F11, B.2.4): Readings::own_settings does not
    /// name them any more. With `reset` they get their defaults. False if their place cannot be written.
    [[nodiscard]] virtual bool answer_own_settings(bool reset) = 0;
    /// OwnSettingsReadings::can_be_stored, for those who do not need the rest of Readings.
    [[nodiscard]] virtual bool own_settings_are_stored() = 0;
    /// False if the calibration cannot start now, or if the boiler cannot heat water on demand: hot water is off, the
    /// boiler is lost, or it takes no temperature for it. The other two always work.
    [[nodiscard]] virtual bool act_on_hybrid(HybridAction action) = 0;
    /// Looks for Bluetooth thermometers. False if a search is running or Bluetooth does not work.
    [[nodiscard]] virtual bool start_bluetooth_scan() = 0;

    // For the broker of the smart home (spec 06).

    /// Sets every field, whatever was in there. `wifi_rssi_dbm` stays empty: the network fills it in afterwards.
    virtual void read(mqtt::LiveValues& target) = 0;
    /// The sensors of burner protection (F05) are gone at the broker, so LiveValues::burner_was_announced can be
    /// forgotten if the protection is still off.
    virtual void burner_sensors_are_gone() = 0;
    /// A message on the topic that keeps the integral over a restart, also one that is retained.
    virtual void take_integral_message(std::string_view text) = 0;
    /// The text for that topic, written into `buffer`, at most kLongestIntegral bytes; empty if none is due. A text
    /// that is due stays so until it is asked for; a newer one takes its place.
    [[nodiscard]] virtual std::string_view integral_to_send(std::span<char> buffer) = 0;
    static constexpr std::size_t kLongestIntegral = 32;
    /// Words on the OpenTherm line that wait to be sent, the oldest first, at most mqtt::kMostLogEntries. Valid during
    /// the job. New ones are collected while the setting OtMqttOut asks for a log (mqtt::collects_log).
    [[nodiscard]] virtual std::span<const link::TrafficEntry> traffic_log() = 0;
    /// Takes away the oldest ones, after they were sent.
    virtual void drop_traffic_log(std::size_t entries) = 0;

protected:
    MainLoop() = default;
    ~MainLoop() = default;
};

/// The partition `nvs` (docs/design-decisions.md, 44). If it does not work, nothing can be stored, and the whole unit
/// goes on with defaults. MainLoop::reset() erases it then.
enum class Storage : std::uint8_t {
    Works,
    Closed,   ///< the settings could not be opened; other parts may still be able to use theirs
    NoFlash,  ///< nvs_flash_init() has failed: nobody can use it, so Wi-Fi has to start with nvs_enable = 0
};

/// A copy of what the main loop knew at the end of its last pass.
struct Facts {
    std::uint32_t uptime_s = 0;
    control::Orders orders;  ///< temperatures of the room and outside, mode, limits
    bool display_is_on = false;
};

enum class StmUpdate : std::uint8_t {
    Installed,
    Failed,     ///< the STM32 may be without a program now: only another update helps
    Busy,       ///< the panel or another update has the lines; nothing was done
    WrongSize,  ///< empty or larger than 64 KB; nothing was done
};

/// All functions may be called from every task.
class Unit {
public:
    Unit(const Unit&) = delete;
    Unit(Unit&&) = delete;
    Unit& operator=(const Unit&) = delete;
    Unit& operator=(Unit&&) = delete;

    /// Runs job(MainLoop&) in the main loop and waits for its end: about 50 ms, at most one job per pass. False if the
    /// main loop had no time: then the job has not run and never will. That is known after 10 s, or after 20 s if the
    /// jobs of other tasks came first. Within the main loop it runs at once.
    /// Hold no lock of the web server or the MQTT client meanwhile, and let no job wait for them to stop: each side
    /// would wait for the other one until the time is up.
    /// The job must be short and must not wait for the network, because the heating waits too. It is copied: results go
    /// into what it captures by reference.
    template <typename Job>
    [[nodiscard]] bool in_main_loop(Job job) {
        return carry_out([](void* pointer, MainLoop& main) { (*static_cast<Job*>(pointer))(main); },
                         std::addressof(job));
    }
    [[nodiscard]] virtual Facts facts() const = 0;
    /// Does not change until the next start.
    [[nodiscard]] virtual Storage storage() const = 0;
    /// Works for 2 to 12 s in the calling task, never in the main loop.
    [[nodiscard]] virtual StmUpdate update_stm32(std::span<const std::uint8_t> program) = 0;
    /// Whoever updates, restores or resets has to have it. After a reset it is kept until the restart, so a restart
    /// must not wait for LockHolder::Reset.
    [[nodiscard]] virtual update::UpdateLock& update_lock() = 0;

protected:
    using Call = void (*)(void* job, MainLoop& main);

    Unit() = default;
    ~Unit() = default;
    [[nodiscard]] virtual bool carry_out(Call call, void* job) = 0;
};

}  // namespace ot3::network
