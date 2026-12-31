#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "json.h"
#include "ot3/mqtt_live.h"

/// The values from the boiler and the sensors, by the names that house.py uses.
namespace ot3::test {

template <typename Integer>
std::optional<Integer> whole_if_any(const json::Value& value) {
    return value.is_null() ? std::nullopt : std::optional(value.integer<Integer>());
}

inline mqtt::SourceReport source_of(const json::Value& value) {
    return {
        .selected = value["selected"].number() != 0.0,
        .connected = value["connected"].number() != 0.0,
        .temperature_c = value["temp"].is_null() ? mqtt::kNoTemperature : static_cast<float>(value["temp"].number()),
        .last_seen_s = whole_if_any<std::uint32_t>(value["seen"]),
    };
}

/// Sets values that the thermostat has from the boiler and its sensors. Returns the names that it does not know.
inline std::vector<std::string> set_live(mqtt::LiveValues& live, const json::Value& values) {
    const auto number = [](const json::Value& value) {
        return value.is_null() ? mqtt::kNoTemperature : static_cast<float>(value.number());
    };
    const auto told = [&](link::BoilerValue& target) {
        return [&target, number](const json::Value& value) {
            target = {.value = value.is_null() ? 0.0F : number(value),
                      .state = value.is_null() ? link::ValueState::NoValue : link::ValueState::Valid};
        };
    };
    const auto flag = [](bool& target) {
        return [&target](const json::Value& value) { target = value.number() != 0.0; };
    };
    const auto byte = [](std::uint8_t& target) {
        return [&target](const json::Value& value) { target = value.integer<std::uint8_t>(); };
    };
    const auto source = [](mqtt::SourceReport& target) {
        return [&target](const json::Value& value) { target = source_of(value); };
    };
    link::BoilerModel& boiler = live.boiler;
    const std::map<std::string, std::function<void(const json::Value&)>> setters = {
        {"room",
         [&](const json::Value& value) {
             live.room.raw_c = value.is_null() ? 0.0F : number(value);
             live.room.ready = live.room.valid = !value.is_null();
             live.room_filtered_c = live.room.raw_c;
         }},
        {"room_failed", flag(live.room.failed)},
        {"room_fallback", flag(live.room_fallback)},
        {"outside", [&](const json::Value& value) { live.outside_c = number(value); }},
        {"curve_outside",
         [&](const json::Value& value) {
             using Origin = control::CurveOutside::Origin;
             live.curve_outside = std::map<std::string, Origin>{
                 {"none", Origin::None},
                 {"live", Origin::Live},
                 {"last", Origin::Last},
                 {"assumed",
                  Origin::Assumed}}.at(value.text());
         }},
        {"flow_setpoint", [&](const json::Value& value) { live.flow_setpoint_c = number(value); }},
        {"boiler_lost", flag(live.boiler_lost)},
        {"cooling_requested", flag(live.cooling_requested)},
        {"ch_active", flag(boiler.ch_active)},
        {"dhw_active", flag(boiler.dhw_active)},
        {"flame", flag(boiler.flame)},
        {"cooling_active", flag(boiler.cooling_active)},
        {"cooling_supported", flag(boiler.cooling_supported)},
        {"fault", flag(boiler.fault)},
        {"diagnostic", flag(boiler.diagnostic)},
        {"fault_flags", byte(boiler.fault_flags)},
        {"oem_fault", byte(boiler.oem_fault)},
        {"modulation", byte(boiler.modulation_percent)},
        {"max_ch",
         [&](const json::Value& value) {
             boiler.max_ch_setpoint_is_known = !value.is_null();
             boiler.max_ch_setpoint_c = value.is_null() ? link::kAssumedChUpperC : value.integer<std::uint8_t>();
         }},
        {"ch_upper", byte(boiler.ch_upper_c)},
        {"flow", told(boiler.flow_c)},
        {"return", told(boiler.return_c)},
        {"dhw", told(boiler.dhw_c)},
        {"dhw2", told(boiler.dhw2_c)},
        {"boiler_outside", told(boiler.outside_c)},
        {"pressure", told(boiler.pressure_bar)},
        {"exhaust",
         [&](const json::Value& value) {
             boiler.exhaust_is_known = true;
             boiler.exhaust_c = value.integer<std::int16_t>();
         }},
        {"integral",
         [&](const json::Value& value) {
             live.integral = value.is_null() ? std::nullopt : std::optional(number(value));
             live.integral_restored = live.integral.has_value();
         }},
        {"wired",
         [&](const json::Value& value) {
             live.wired_c = value.is_null() ? std::nullopt : std::optional(number(value));
         }},
        {"builtin",
         [&](const json::Value& value) {
             live.builtin_c = value.is_null() ? std::nullopt : std::optional(number(value));
         }},
        {"ble",
         [&](const json::Value& value) {
             live.bluetooth.reset();
             if (!value.is_null()) {
                 live.bluetooth = {
                     .connected = value["connected"].number() != 0.0,
                     .battery_mv = whole_if_any<std::uint16_t>(value["mv"]),
                     .battery_percent = whole_if_any<std::uint8_t>(value["percent"]),
                     .humidity_percent = whole_if_any<std::uint8_t>(value["humidity"]),
                     .temperature_c = number(value["temp"]),
                     .packet_loss_percent = whole_if_any<std::uint8_t>(value["loss"]),
                     .rssi_dbm = whole_if_any<std::int8_t>(value["rssi"]),
                     .last_seen_s = whole_if_any<std::uint32_t>(value["seen"]),
                 };
             }
         }},
        {"src_pushed_room", source(live.pushed_room)},
        {"src_builtin", source(live.builtin)},
        {"src_wired", source(live.wired)},
        {"src_pushed_outside", source(live.pushed_outside)},
        {"src_diyless", source(live.diyless)},
        {"src_open_weather_map", source(live.open_weather_map)},
        {"src_weather_api", source(live.weather_api)},
        {"display_level", byte(live.display.level)},
        {"display_lit", flag(live.display.lit)},
        {"display_dimmed", flag(live.display.dimmed)},
        {"ambient", [&](const json::Value& value) { live.display.ambient_light = value.integer<std::uint16_t>(); }},
        {"rssi", [&](const json::Value& value) { live.wifi_rssi_dbm = whole_if_any<std::int32_t>(value); }},
    };
    std::vector<std::string> unknown;
    for (const auto& [key, value] : values.members()) {
        const auto setter = setters.find(key);
        if (setter == setters.end()) {
            unknown.push_back(key);
        } else {
            setter->second(value);
        }
    }
    return unknown;
}

}  // namespace ot3::test
