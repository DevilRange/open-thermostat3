#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "ot3/mqtt_availability.h"

/// The sensors that Home Assistant gets (spec 03d, 4.7, last table), in the order in which they are announced. Every
/// text counts: with another object name a user gets a new entity and loses the history of the old one.
namespace ot3::mqtt {

struct Quantity {
    bool binary = false;            ///< binary_sensor, otherwise sensor
    std::string_view unit;          ///< empty = none
    std::uint8_t digits = 0;        ///< behind the point; not for a binary one
    std::string_view device_class;  ///< empty = none
    bool is_text = false;           ///< see MqttDeviations::fault_flags_are_text
};

inline constexpr Quantity kBattery{.binary = false, .unit = "%", .digits = 0, .device_class = "battery"};
inline constexpr Quantity kMillivolt{.binary = false, .unit = "mV", .digits = 0, .device_class = "voltage"};
inline constexpr Quantity kSignalStrength{
    .binary = false,
    .unit = "dBm",
    .digits = 0,
    .device_class = "signal_strength",
};
inline constexpr Quantity kPercent{.binary = false, .unit = "%", .digits = 0, .device_class = ""};
inline constexpr Quantity kSeconds{.binary = false, .unit = "s", .digits = 0, .device_class = "duration"};
inline constexpr Quantity kFineTemperature{.binary = false, .unit = "°C", .digits = 2, .device_class = "temperature"};
inline constexpr Quantity kHumidity{.binary = false, .unit = "%", .digits = 0, .device_class = "humidity"};
inline constexpr Quantity kBinary{.binary = true, .unit = "", .digits = 0, .device_class = ""};
inline constexpr Quantity kTemperature{.binary = false, .unit = "°C", .digits = 1, .device_class = "temperature"};
inline constexpr Quantity kPressure{.binary = false, .unit = "bar", .digits = 2, .device_class = ""};
inline constexpr Quantity kPlain{.binary = false, .unit = "", .digits = 0, .device_class = ""};
inline constexpr Quantity kText{.binary = false, .unit = "", .digits = 0, .device_class = "", .is_text = true};
inline constexpr Quantity kFactor{.binary = false, .unit = "", .digits = 2, .device_class = ""};
inline constexpr Quantity kDecibel{.binary = false, .unit = "dBm", .digits = 0, .device_class = ""};

struct Entity {
    std::string_view object;       ///< part of the topic and of the unique ID
    std::string_view name;         ///< shown to the user
    std::string_view key;          ///< of its value in the state message
    Group group = Group::Climate;  ///< decides whether it is available
    Quantity quantity;
    std::string_view icon;  ///< empty = none
};

inline constexpr auto kEntities = std::to_array<Entity>({
    {"bleBatt", "BLE Battery", "bleBattLevel", Group::Bluetooth, kBattery, ""},
    {"bleBattVoltage", "BLE Battery Voltage", "bleBatt", Group::Bluetooth, kMillivolt, "mdi:current-dc"},
    {"bleRssi", "BLE RSSI", "bleRssi", Group::Bluetooth, kSignalStrength, "mdi:signal"},
    {"bleLoss", "BLE Loss Rate", "blePacketLossRatio", Group::Bluetooth, kPercent, "mdi:network-strength-1-alert"},
    {"bleLastSeen", "BLE Last Seen", "bleLastSeen", Group::Bluetooth, kSeconds, ""},
    {"bleTemp", "BLE Temperature", "bleTemp", Group::Bluetooth, kFineTemperature, "mdi:thermometer-bluetooth"},
    {"bleHumid", "BLE Humidity", "bleHumidity", Group::Bluetooth, kHumidity, ""},
    {"otFlameLevel", "Flame Level", "FlameLevel", Group::OpenTherm, kPercent, "mdi:fire-circle"},
    {"otFlameState", "Flame State", "FlameState", Group::OpenTherm, kBinary, "mdi:fire"},
    {"otCHTemperature", "CH Temperature", "CHTemperature", Group::OpenTherm, kTemperature, "mdi:radiator"},
    {"otCHSetpoint", "CH Setpoint", "CHSetpoint", Group::OpenTherm, kTemperature, "mdi:radiator"},
    {"otCHActive", "CH State", "CHState", Group::OpenTherm, kBinary, "mdi:radiator"},
    {
        "otCHUpper",
        "CH Boiler Temp Limit",
        "chBoilerUpper",
        Group::OpenTherm,
        kTemperature,
        "mdi:thermometer-chevron-up",
    },
    {"otCHMax", "CH Boiler Max Temp", "chBoilerMax", Group::OpenTherm, kTemperature, "mdi:thermometer-chevron-up"},
    {"otCHPressure", "CH Water Pressure", "CHPressure", Group::OpenTherm, kPressure, "mdi:gauge"},
    {"otCHRetTemp", "CH Return Temperature", "CHRetTemp", Group::OpenTherm, kTemperature, "mdi:radiator"},
    {"otDhwState", "DHW State", "DHWState", Group::OpenTherm, kBinary, "mdi:water-pump"},
    {"otDhwTemp", "DHW Temperature", "DHWTemperature", Group::OpenTherm, kTemperature, "mdi:water-pump"},
    {"otDhwTemp2", "DHW Temperature2", "DHW2Temperature", Group::OpenTherm, kTemperature, "mdi:water-pump"},
    {
        "otOutdoorTemp",
        "OpenTherm Outdoor Temperature",
        "OtOutsideTemp",
        Group::OpenTherm,
        kTemperature,
        "mdi:home-thermometer-outline",
    },
    {"otExhaustTemp", "Exhaust Temperature", "ExhaustTemp", Group::OpenTherm, kTemperature, "mdi:smoke"},
    {"otDiagnostics", "Diagnostic", "DiagnosticState", Group::OpenTherm, kBinary, "mdi:account-wrench"},
    {"otFault", "Fault", "FaultState", Group::OpenTherm, kBinary, "mdi:water-boiler-alert"},
    {"otFaultCode", "Fault Code", "FaultCode", Group::OpenTherm, kPlain, "mdi:chat-alert-outline"},
    {"otFaultFlags", "Fault Flags", "FaultFlags", Group::OpenTherm, kText, "mdi:alert-box-outline"},
    {"otConnState", "OpenTherm Connection State", "OTConnState", Group::OpenTherm, kBinary, "mdi:connection"},
    {"piFactorI", "PI factor I", "IntegralTerm", Group::Climate, kFactor, "mdi:alpha-i-circle-outline"},
    {"mqttSenTemp", "MQTT Sensor Temperature", "mqttSenTemp", Group::PushedRoom, kTemperature, ""},
    {
        "mqttSenConnState",
        "MQTT Sensor Connection State",
        "mqttSenConnState",
        Group::PushedRoom,
        kBinary,
        "mdi:connection",
    },
    {"mqttSenState", "MQTT Sensor State", "mqttSenState", Group::PushedRoom, kBinary, ""},
    {"mqttSenLastSeen", "MQTT Sensor Last Seen", "mqttSenLastSeen", Group::PushedRoom, kSeconds, ""},
    {"mqttOutSenTemp", "MQTT Out Sensor Temperature", "mqttOutSenTemp", Group::PushedOutside, kTemperature, ""},
    {
        "mqttOutSenConnState",
        "MQTT Out Sensor Connection State",
        "mqttOutSenConnState",
        Group::PushedOutside,
        kBinary,
        "mdi:connection",
    },
    {"mqttOutSenState", "MQTT Out Sensor State", "mqttOutSenState", Group::PushedOutside, kBinary, ""},
    {"mqttOutSenLastSeen", "MQTT Out Sensor Last Seen", "mqttOutSenLastSeen", Group::PushedOutside, kSeconds, ""},
    {"intSenTemp", "Internal Sensor Temperature", "intSenTemp", Group::Builtin, kTemperature, ""},
    {
        "intSenConnState",
        "Internal Sensor Connection State",
        "intSenConnState",
        Group::Builtin,
        kBinary,
        "mdi:connection",
    },
    {"intSenState", "Internal Sensor State", "intSenState", Group::Builtin, kBinary, ""},
    {"stmExtSenTemp", "STM32 Ext Sensor Temperature", "stmExtSenTemp", Group::Wired, kTemperature, ""},
    {
        "stmExtSenConnState",
        "STM32 Ext Sensor Connection State",
        "stmExtSenConnState",
        Group::Wired,
        kBinary,
        "mdi:connection",
    },
    {"stmExtSenState", "STM32 Ext Sensor State", "stmExtSenState", Group::Wired, kBinary, ""},
    {"stmExtSenLastSeen", "STM32 Ext Sensor Last Seen", "stmExtSenLastSeen", Group::Wired, kSeconds, ""},
    {"dlOutSenTemp", "Diyless Out Sensor Temperature", "diylessOutSenTemp", Group::Diyless, kTemperature, ""},
    {
        "dlOutSenConnState",
        "Diyless Out Sensor Connection State",
        "diylessOutSenConnState",
        Group::Diyless,
        kBinary,
        "mdi:connection",
    },
    {"dlOutSenState", "Diyless Out Sensor State", "diylessOutSenState", Group::Climate, kBinary, ""},
    {"dlOutSenLastSeen", "Diyless Out Sensor Last Seen", "diylessOutSenLastSeen", Group::Diyless, kSeconds, ""},
    {
        "owmOutSenTemp",
        "OpenWeatherMap Out Sensor Temperature",
        "openWeatherMapOutSenTemp",
        Group::OpenWeatherMap,
        kTemperature,
        "",
    },
    {
        "owmOutSenConnState",
        "OpenWeatherMap Out Sensor Connection State",
        "openWeatherMapOutSenConnState",
        Group::OpenWeatherMap,
        kBinary,
        "mdi:connection",
    },
    {"owmOutSenState", "OpenWeatherMap Out Sensor State", "openWeatherMapOutSenState", Group::Climate, kBinary, ""},
    {
        "owmOutSenLastSeen",
        "OpenWeatherMap Out Sensor Last Seen",
        "openWeatherMapOutSenLastSeen",
        Group::OpenWeatherMap,
        kSeconds,
        "",
    },
    {
        "wapiOutSenTemp",
        "WeatherApi Out Sensor Temperature",
        "weatherApiOutSenTemp",
        Group::WeatherApi,
        kTemperature,
        "",
    },
    {
        "wapiOutSenConnState",
        "WeatherApi Out Sensor Connection State",
        "weatherApiOutSenConnState",
        Group::WeatherApi,
        kBinary,
        "mdi:connection",
    },
    {"wapiOutSenState", "WeatherApi Out Sensor State", "weatherApiOutSenState", Group::Climate, kBinary, ""},
    {
        "wapiOutSenLastSeen",
        "WeatherApi Out Sensor Last Seen",
        "weatherApiOutSenLastSeen",
        Group::WeatherApi,
        kSeconds,
        "",
    },
    {
        "outdoorTemp",
        "Outdoor Temperature",
        "OutsideTemp",
        Group::OpenTherm,
        kTemperature,
        "mdi:home-thermometer-outline",
    },
    {"wifiRssi", "WiFi RSSI", "WiFiRssi", Group::Climate, kDecibel, "mdi:signal"},
    {"scheduleState", "Schedule State", "scheduleEnabled", Group::Climate, kBinary, "mdi:connection"},
    {"dispLit", "Display Backlight State", "dispLit", Group::Climate, kBinary, ""},
    {"dispDim", "Display Dim State", "dispDim", Group::Climate, kBinary, ""},
    {"dispOnLvl", "Display On Level", "dispOnLvl", Group::Climate, kPlain, ""},
    {"dispDimLvl", "Display Dim Level", "dispDimLvl", Group::Climate, kPlain, ""},
    {"dispCurrLvl", "Display Current Level", "dispCurrLvl", Group::Climate, kPlain, ""},
    {"ambLight", "Ambient Light Level", "ambLight", Group::Climate, kPlain, ""},
    {"uptime", "Uptime", "uptime", Group::Climate, kSeconds, ""},
});

/// Not in the original: the built-in sensor stands in for the chosen one, which has failed (F01).
inline constexpr std::string_view kFallbackKey = "roomFallback";
inline constexpr Entity kFallbackEntity{
    .object = "roomFallback",
    .name = "Room Sensor Fallback",
    // The broker still has this announcement after the way back to the original, whose state has no such key. Without
    // the default, Home Assistant would write a warning for each state message.
    .key = "roomFallback | default(false)",
    .group = Group::Climate,
    .quantity = {.binary = true, .unit = "", .digits = 0, .device_class = "problem"},
    .icon = "",
};

/// Not in the original: the outside temperature is unknown, and the heating curve works as at 0 °C (decision 65). As an
/// attribute it tells all four cases. Without the key in the state the comparison gives "off".
inline constexpr std::string_view kCurveOutsideKey = "curveOutsideState";
inline constexpr std::string_view kCurveOutsideAttribute =
    "{{ {'outside_value': value_json.curveOutsideState | default(none)} | tojson }}";
inline constexpr Entity kOutsideFallbackEntity{
    .object = "outsideFallback",
    .name = "Outside Temperature Fallback",
    .key = "curveOutsideState == 'assumed'",
    .group = Group::Climate,
    .quantity = {.binary = true, .unit = "", .digits = 0, .device_class = "problem"},
    .icon = "",
};

/// F04, not in the original: its entity of the built-in sensor (key `intSenTemp`) reads this instead, so that it has a
/// value with every room source. While this sensor is the source, both keys hold the same number. Without a good
/// reading the state has no such key. The default makes the value unknown then: without it, the text would be empty,
/// which Home Assistant ignores, and the last value would stay.
inline constexpr std::string_view kBuiltinKey = "intSenTemp";
inline constexpr std::string_view kBuiltinWithAnySourceKey = "SensorInt | default(none)";

/// Our versions 0.9.0 and 1.0.0 had a second entity for it, "Built-in sensor temperature". It is removed.
inline constexpr std::string_view kOldBuiltinObject = "builtinSensorTemp";

}  // namespace ot3::mqtt
