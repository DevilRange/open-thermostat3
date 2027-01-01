#pragma once

#include <bitset>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/burner_report.h"
#include "ot3/hold.h"
#include "ot3/hybrid_result.h"
#include "ot3/ot_boiler.h"
#include "ot3/ot_capability.h"
#include "ot3/ot_presence.h"
#include "ot3/outside_temperature.h"
#include "ot3/sensor_fallback.h"
#include "ot3/sensors_ble_scan_list.h"
#include "ot3/settings_table.h"

/// What the web answers tell besides the settings (spec 03c, 4.3 and 4.7). The application fills it in the main loop,
/// right before an answer is made; the texts have to live as long as the job.
///
/// A default here means "not known". A part has none that could be taken for a reading, so whoever fills a part names
/// all of it at once ({.a = …, .b = …}) and the compiler reports what is left out. A part that is not filled at all is
/// zero.
namespace ot3::network {

inline constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();

/// Internal memory.
struct MemoryReadings {
    std::uint32_t free_bytes;
    std::uint32_t largest_block_bytes;
    std::uint32_t lowest_free_bytes;  ///< since the start
};

struct RoomSensorReadings {
    enum class Health : std::uint8_t {
        Waiting,  ///< no value yet
        Good,
        Warning,  ///< the value still counts, but something is wrong
        Failed,
    };
    Health health;                    ///< of the chosen sensor, also while the built-in one stands in for it (F01)
    float temperature_c = kUnknown;   ///< with the offset, not filtered
    std::uint32_t last_seen_s;        ///< age of the last value, 0: none yet (B94)
    control::FallbackState fallback;  ///< Orders::room_fallback (F01)
    std::optional<float> builtin_c;   ///< Orders::builtin_c while another sensor is the source (F04)
};

/// The chosen Bluetooth thermometer.
struct BluetoothReadings {
    std::int16_t signal_dbm;
    std::optional<std::uint16_t> battery_mv;      ///< nothing: not told
    std::optional<std::uint8_t> battery_percent;  ///< nothing: not told
    std::string_view loss = "--";                 ///< "33% (2 / 1)", from sensors::LossText
    bool repeats_itself;                          ///< it has failed because of that (F12)
};

/// The search for thermometers.
struct ScanReadings {
    bool running;
    std::span<const sensors::FoundThermometer> found;
};

/// A source of the outside temperature.
struct OutsideSourceReadings {
    bool enabled;    ///< selected; for the wired sensor without meaning
    bool connected;  ///< it has a current value
    bool warning;    ///< of the wired sensor only
    float temperature_c;
    float feels_like_c;  ///< of the weather services only
    std::uint32_t last_seen_s;
};

struct OutsideReadings {
    float selected_c = kUnknown;  ///< of the selected source
    control::CurveOutside curve{.value_c = kUnknown, .origin = control::CurveOutside::Origin::None};
    OutsideSourceReadings wired;
    OutsideSourceReadings pushed;
    OutsideSourceReadings diyless;
    OutsideSourceReadings weather_api;
    OutsideSourceReadings open_weather_map;
};

struct BoilerReadings {
    link::BoilerModel model;
    bool is_lost;                                          ///< no valid answer for 60 s; the start counts as one
    link::Connection connection = link::Connection::None;  ///< whether the last answer was in time
    bool cooling_requested;                                ///< the bit for cooling in the status that is sent now
    float flow_target_c;                                   ///< the one that is sent now
    float remote_target_c;                                 ///< message 9
    std::uint8_t remote_function;                          ///< message 100
    std::string_view error_statistics;                     ///< from link::StatisticsText
};

/// What the STM32 says about itself (F15). Only to be shown: nobody has compared it with a real chip.
struct ChipReadings {
    std::uint8_t cpu_version;
    std::uint8_t program_version;
    std::uint8_t board_revision;
    std::uint32_t raw_uptime;  ///< at the time of the answer, in a unit that nobody has told (F15)
};

/// The pulses that bring a silent STM32 back (F13).
struct ChipRestartReadings {
    bool is_silent = false;
    std::uint32_t count = 0;       ///< since our start
    std::uint32_t last_s_ago = 0;  ///< nothing useful while `count` is 0
};

/// Figures of Hybrid since the start (hybrid::Statistics).
struct HybridFigures {
    std::uint16_t starts;
    std::uint16_t burn_minutes;
    float mean_burn_s = kUnknown;
    float room_error_k = kUnknown;
    float cool_return_percent = kUnknown;
};

/// Of the algorithm Hybrid (spec 04b, 4.8).
struct HybridReadings {
    hybrid::Result result;
    HybridFigures figures;
    bool pulses_at_lowest_power;  ///< spec 04b, 4.5
    bool looks_like_heat_pump;
    bool modulation_limit_works;  ///< the boiler does not ignore ID 14
    bool calibrating;
    bool hot_water_boost;
    const link::CapabilityMap* abilities = nullptr;  ///< which data IDs the boiler knows
};

/// Boost, away or vacation.
struct HoldReadings {
    schedule::HoldMode mode;
    float temperature_c;
    std::int64_t until_s;                 ///< Unix time, 0: no end, or the unit has no clock yet
    std::optional<std::uint32_t> left_s;  ///< until the end, counted without a clock; nothing: no end
};

/// What the weekly schedule does next.
struct NextPointReadings {
    std::string_view time;  ///< in the form of Readings::local_time
    float setpoint_c;       ///< within the limits of the room setpoint
};

struct MqttReadings {
    bool in_use;  ///< set up and started
    bool connected;
    std::string_view error;          ///< empty: no other text is known
    std::string_view room_topic;     ///< where the room temperature is expected
    std::string_view outside_topic;  ///< the same for the outside temperature
};

struct WifiReadings {
    std::string_view name;  ///< of the network
    std::int8_t signal_dbm;
    std::string_view address;
    std::string_view host_name;
    std::string_view setup_name;  ///< of the open network of the set-up portal
    bool in_setup;
    bool connected;
    bool is_kept;  ///< false: the network that was entered last could not be stored
};

/// The settings that only this firmware has. They live in a place of their own (docs/features/F11, B.2).
struct OwnSettingsReadings {
    bool can_be_stored;
    /// Those that act again after a visit to the original, until the user has answered.
    std::bitset<settings::kCount> back_in_use;
};

/// A start without Bluetooth, MQTT and weather, after several early crashes (decision 68).
struct ReducedStartReadings {
    bool active = false;
    std::uint32_t minutes_left = 0;  ///< until everything is tried again
};

struct Readings {
    std::string_view firmware_version;
    std::uint32_t uptime_s = 0;
    std::string_view restart_reason;  ///< of the last one, empty if somebody wanted it
    ReducedStartReadings reduced_start{};
    std::string_view local_time;  ///< "2026-01-14 18:20:05" (B95), empty: not known
    bool storage_works = true;    ///< filled by the network from Unit::storage()
    WifiReadings wifi{};          ///< filled by the network itself
    MemoryReadings memory{};
    float integral = 0.0F;         ///< of the PID
    float pid_floor_c = kUnknown;  ///< the floor in use, 0: none; not known before the control has run
    RoomSensorReadings room_sensor{};
    BluetoothReadings bluetooth{};
    ScanReadings bluetooth_scan{};
    HybridReadings hybrid{};
    HoldReadings hold{};
    std::optional<NextPointReadings> next_point;  ///< nothing: no point will act
    OutsideReadings outside{};
    BoilerReadings boiler{};
    std::optional<ChipReadings> chip;  ///< nothing: no answer since it was started or asked last
    ChipRestartReadings chip_restarts{};
    MqttReadings mqtt{};
    std::bitset<settings::kCount> not_stored;  ///< in use, but the storage has refused them: lost at the next start
    OwnSettingsReadings own_settings{};
    const control::BurnerReport* burner_protection = nullptr;  ///< F05; nothing: the control has not run yet
};

}  // namespace ot3::network
