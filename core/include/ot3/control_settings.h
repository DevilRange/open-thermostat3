#pragma once

#include <array>
#include <cstdint>

#include "ot3/requests.h"
#include "ot3/sensors_ble_packet.h"

namespace ot3::control {

/// Defaults of spec 01, section 6.
namespace defaults {
inline constexpr float kPidKp = 30.0F;
inline constexpr float kPidKi = 0.01F;
inline constexpr float kBandTopK = 0.15F;
inline constexpr float kBandBottomK = -0.15F;
inline constexpr float kCurveOffsetC = 54.0F;
inline constexpr float kCurveSlope = -1.2F;
inline constexpr float kRoomSetpointC = 21.0F;
inline constexpr float kManualSetpointC = 50.0F;
inline constexpr float kSensorFailureSetpointC = 45.0F;
inline constexpr float kRoomFilterFactor = 0.00833F;
inline constexpr float kFaultChangeThresholdK = 1.5F;
inline constexpr std::uint8_t kFaultCountIgnore = 3;
inline constexpr float kHotWaterSetpointC = 60.0F;
inline constexpr std::uint8_t kMasterId = 255;
inline constexpr std::uint8_t kMaxModulationPercent = 100;
}  // namespace defaults

/// Names from storage other than these four must be handed over as `Off` (spec 01, 4.1).
enum class HeatingMode : std::uint8_t { Off, Heat, Manual, Cool };

/// Setting `heatingAlgorithm`. Every other number means Pid (spec 01, 4.5).
enum class Algorithm : std::uint8_t { Pid = 0, Curve = 1, ConstantFlow = 2, Hybrid = 3 };

/// Setting `roomTempSource`.
enum class RoomSource : std::uint8_t { Builtin = 0, Pushed = 1, Ble = 2, External = 3 };

/// Setting `outsideTempSource`.
enum class OutsideSource : std::uint8_t {
    External = 0,
    Boiler = 1,
    Pushed = 2,
    Diyless = 3,
    WeatherApi = 4,
    OpenWeatherMap = 5,
    BoilerDefault = 6,
};

struct PidGains {
    float kp = defaults::kPidKp;  ///< degrees of flow per kelvin
    float ki = defaults::kPidKi;  ///< degrees of flow per kelvin and pass
};

/// The on/off band around the room setpoint and the straight line behind it (spec 01, 4.6).
struct BandSettings {
    float top_k = defaults::kBandTopK;
    float bottom_k = defaults::kBandBottomK;
    float curve_offset_c = defaults::kCurveOffsetC;
    float curve_slope = defaults::kCurveSlope;
};

/// F05, burner protection. A value outside its limits acts like the nearest one inside.
struct BurnerProtectionSettings {
    static constexpr std::uint8_t kHighestLevel = 3;
    static constexpr std::uint8_t kShortestRestMinutes = 10;
    static constexpr std::uint8_t kLongestRestMinutes = 45;
    static constexpr float kLowestLimitK = 0.1F;
    static constexpr float kHighestLimitK = 0.5F;

    std::uint8_t level = 0;         ///< `burnerProt`: 1 gentle, 2 balanced, 3 few starts; anything else = off
    std::uint8_t rest_minutes = 0;  ///< `bpRest`; 0 = as the level
    float limit_k = 0.0F;           ///< `bpLimit`; 0 = as the level
    /// Not a setting: in this start none of its code runs, that of its display part neither (design decision 68). The
    /// same in all settings of a start, from the first ones on.
    bool left_out = false;
};

/// Settings of spec 01, section 6, with their defaults.
struct HeatingSettings {
    HeatingMode mode = HeatingMode::Off;
    Algorithm algorithm = Algorithm::Pid;
    float room_setpoint_c = defaults::kRoomSetpointC;  ///< already chosen by schedule, hold and buttons
    PidGains pid;
    BandSettings band;
    float ch_min_c = 0.0F;     ///< 0 = none
    float ch_max_c = 0.0F;     ///< 0 = none
    float pid_floor_c = 0.0F;  ///< F10: at or below this the PID switches heating off; 0 = none, so at 10
    float manual_setpoint_c = defaults::kManualSetpointC;
    bool heat_on_sensor_failure = false;
    float sensor_failure_setpoint_c = defaults::kSensorFailureSetpointC;
    float room_filter_factor = defaults::kRoomFilterFactor;  ///< above 0, at most 1
    BurnerProtectionSettings burner_protection;
};

struct SensorSettings {
    RoomSource room_source = RoomSource::Builtin;
    sensors::BleAddressText ble_address{};  ///< `bleSensorAddr` as usable_address() gives it
    OutsideSource outside_source = OutsideSource::BoilerDefault;
    std::int8_t room_offset_steps = 0;     ///< `intSensorOffset`, steps of 0.05 K
    std::int8_t outside_offset_steps = 0;  ///< `extSensorOffset`, steps of 0.05 K
    bool use_feels_like = false;
    bool weather_is_incomplete = false;  ///< the chosen weather service cannot be asked (B181)
    bool fallback_to_builtin = false;    ///< `sensorFallback` (F01)
    /// Not a setting: this start does without Bluetooth, MQTT and weather services (design decision 68). A room sensor
    /// that needs them has failed from the first second, and the built-in one stands in, whatever
    /// `fallback_to_builtin` says; the heating curve waits for no first value from them. The same in all settings of a
    /// start, from the first ones on, because a change of it alone is not noticed.
    bool network_sources_left_out = false;
    /// `sensorFaultChangeThreshold` and `sensorFaultCountIgnore`, for the external sensor only.
    float fault_change_threshold_k = defaults::kFaultChangeThresholdK;
    std::uint8_t fault_count_ignore = defaults::kFaultCountIgnore;
};

struct HotWaterSettings {
    bool enabled = true;
    float setpoint_c = defaults::kHotWaterSetpointC;
    bool legionella_boost = false;
    std::uint8_t legionella_weekday = 0;  ///< 0 = Sunday
};

/// Settings that go to the boiler as they are (spec 02, section 3).
struct BoilerSettings {
    std::uint8_t master_id = defaults::kMasterId;
    std::uint8_t max_modulation_percent = defaults::kMaxModulationPercent;
    bool repeat_max_modulation = false;  ///< send ID 14 for ever instead of three times
    bool finds_exhaust_format = false;   ///< `exhaustOther` (F02); only for display
};

struct ControlSettings {
    HeatingSettings heating;
    SensorSettings sensors;
    HotWaterSettings hot_water;
    BoilerSettings boiler;
};

}  // namespace ot3::control
