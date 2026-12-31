#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

/// The thermostat as the simulation sees it: values, bytes and time go in, bytes come out. A small adapter fulfils this
/// interface with the modules of core/; StandIn (stand_in.h) fulfils it with a deliberately simple controller.
namespace ot3::sim {

/// "No heating" as a flow setpoint (spec 01, section 2).
inline constexpr double kIdleFlowC = 10.0;

enum class HeatingMode : std::uint8_t { Off, Heat, Manual, Cool };
enum class Algorithm : std::uint8_t { Pid = 0, Curve = 1, ConstantFlow = 2, Hybrid = 3 };
inline constexpr std::array kAlgorithms{Algorithm::Pid, Algorithm::Curve, Algorithm::ConstantFlow, Algorithm::Hybrid};
enum class RoomSource : std::uint8_t { Builtin = 0, Pushed = 1, Ble = 2, External = 3 };
enum class OutsideSource : std::uint8_t {
    External = 0,
    Boiler = 1,
    Pushed = 2,
    Diyless = 3,
    WeatherApi = 4,
    OpenWeatherMap = 5,
    BoilerDefault = 6,
};

/// What the user has chosen. `room_setpoint_c` already includes schedule and hold: the simulated household does them
/// until core/ has them (milestone M5).
struct UserSettings {
    HeatingMode mode = HeatingMode::Heat;
    Algorithm algorithm = Algorithm::Pid;
    float room_setpoint_c = 0.0F;
    float kp = 0.0F;
    float ki = 0.0F;
    float band_top_k = 0.0F;
    float band_bottom_k = 0.0F;
    float curve_offset_c = 0.0F;
    float curve_slope = 0.0F;
    float room_filter_factor = 0.0F;
    float ch_min_c = 0.0F;     ///< below 10 = none
    float ch_max_c = 0.0F;     ///< up to 10 = none
    float pid_floor_c = 0.0F;  ///< up to 10 = none
    float manual_setpoint_c = 0.0F;
    bool heat_on_sensor_failure = false;
    float sensor_failure_setpoint_c = 0.0F;
    RoomSource room_source = RoomSource::Builtin;
    OutsideSource outside_source = OutsideSource::BoilerDefault;
    bool hot_water = true;
    float hot_water_setpoint_c = 0.0F;
    bool legionella_boost = false;
    std::uint8_t legionella_weekday = 0;  ///< 0 = Sunday
    std::uint8_t burner_protection = 0;   ///< level of F05; 0 = off, as the original
    bool sensor_fallback = false;         ///< F01; the original has none
};

/// Local time as the thermostat knows it from the network.
struct WallClock {
    bool valid = false;
    std::int64_t unix_s = 0;
    std::uint8_t weekday = 0;  ///< 0 = Sunday
    std::uint8_t hour = 0;
    std::uint8_t minute = 0;
    std::uint16_t day_of_year = 0;  ///< 0 = 1 January
};

/// The tasks of the device read the clock themselves, at different moments. In milliseconds after `StepInput::now_ms`,
/// where a pass of the main
/// loop begins; negative = before it.
struct Moments {
    std::int32_t pass_ms = 0;         ///< of a slow pass that ends in this step: its begin, 0 or negative
    std::int32_t pushed_room_ms = 0;  ///< the time that the value gets
    std::int32_t pushed_outside_ms = 0;
    std::int32_t weather_ms = 0;
    std::int32_t boiler_task_ms = 0;
    bool boiler_task_first = false;  ///< it runs before the main loop has handed anything over
    bool main_loop_is_busy = false;  ///< the pass that began earlier goes on: only the boiler's task runs
};

/// What reached the thermostat since the step before.
struct StepInput {
    std::uint32_t now_ms = 0;  ///< the thermostat's own counter: starts at 0 after a restart and wraps
    WallClock clock;
    bool network = true;
    UserSettings settings;
    bool settings_changed = false;
    std::optional<float> builtin_c;            ///< what the built-in sensor answers if it is read now; empty = silent
    std::optional<float> pushed_room_c;        ///< a message that arrived
    std::optional<float> ble_c;                ///< an advertisement that arrived
    std::optional<float> pushed_outside_c;     ///< a message that arrived
    std::optional<float> weather_c;            ///< an answer of the chosen weather service that arrived
    std::span<const std::uint8_t> from_stm32;  ///< UART bytes: boiler answers and reports of the external sensor
    Moments moments;
};

/// What Hybrid has learned and keeps, over restarts too (spec 04, 4.4, 4.9, 4.13; spec 04b, 4.1). NaN = not known yet.
struct HybridMemory {
    float trim_k = 0.0F;
    float design_flow_c = std::numeric_limits<float>::quiet_NaN();
    float lowest_flow_c = std::numeric_limits<float>::quiet_NaN();    ///< used while pulsing
    float steady_flow_c = std::numeric_limits<float>::quiet_NaN();    ///< used while pulsing if the lowest is unknown
    float outside_short_c = std::numeric_limits<float>::quiet_NaN();  ///< filter of 2 h, for the flow (04, 4.2)
    float outside_long_c = std::numeric_limits<float>::quiet_NaN();   ///< filter of 25 h, for the heating limit
    float assist_k = 0.0F;  ///< what the reach assist adds to the design flow for a time (04, 4.13)
    bool assists = false;   ///< it raises the curve now
    /// The condensing guard holds the flow here (04, 4.12). It stays for hours after the return was too warm.
    float guard_c = std::numeric_limits<float>::quiet_NaN();
    bool on_fallback = false;  ///< without an outside temperature the room alone decides (04, 4.5)
};

/// What Hybrid does about the burner now (spec 04, 4.10).
enum class HybridPhase : std::uint8_t {
    Rests,    ///< no demand
    Limited,  ///< too warm outside for heating
    Heats,    ///< the flow follows the demand
    Holds,    ///< a burn that has just begun gets another setpoint
    Pulses,   ///< on and off at low load
    Waits,    ///< lock after a short burn
};
[[nodiscard]] constexpr bool flow_is_demand(HybridPhase phase) {
    return phase == HybridPhase::Heats || phase == HybridPhase::Holds;
}

/// What the thermostat thinks. For the rules, the comparison and the recording; the simulated house never uses it.
struct ThermostatState {
    float flow_setpoint_c = static_cast<float>(kIdleFlowC);  ///< ID 1 if it was sent now
    bool heating = false;                                    ///< CH bit if ID 0 was sent now
    bool hot_water = false;
    bool cooling = false;
    float room_c = std::numeric_limits<float>::quiet_NaN();     ///< filtered, as the control uses it; NaN = none
    float outside_c = std::numeric_limits<float>::quiet_NaN();  ///< NaN = unknown
    float integral_c = 0.0F;                                    ///< of the PID
    HybridMemory hybrid;
    HybridPhase hybrid_phase = HybridPhase::Rests;
    bool room_failed = false;  ///< the sensor-failure state
    bool on_builtin = false;   ///< the built-in sensor stands in for the chosen one (F01)
    bool link_lost = false;
    bool locked_out = false;   ///< heating is held back after a short burn (Hybrid)
    bool window_open = false;  ///< heating is held back by the open-window detection (Hybrid)
    bool held_back = false;    ///< by burner protection (F05)
};

enum class StartReason : std::uint8_t {
    PowerOn,  ///< only what is in flash is left
    Restart,  ///< RTC memory is left too
};

class Thermostat {
public:
    Thermostat() = default;
    Thermostat(const Thermostat&) = delete;
    Thermostat& operator=(const Thermostat&) = delete;
    Thermostat(Thermostat&&) = delete;
    Thermostat& operator=(Thermostat&&) = delete;
    virtual ~Thermostat() = default;

    /// Called before the first step and after every restart. The object itself keeps what flash, RTC memory and the
    /// MQTT broker would keep, and forgets everything else.
    virtual void start(StartReason reason, const StepInput& first) = 0;
    /// One round of all tasks. Appends the bytes for the STM32 to `to_stm32`.
    virtual void step(const StepInput& input, std::vector<std::uint8_t>& to_stm32) = 0;
    [[nodiscard]] virtual ThermostatState state() const = 0;
};

}  // namespace ot3::sim
