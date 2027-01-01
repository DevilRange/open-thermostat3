#include <array>

#include "error_text.h"
#include "ot3/boiler_faults.h"
#include "ot3/ot_exhaust.h"
#include "ot3/room_source_names.h"
#include "ot3/settings_config.h"
#include "short_text.h"
#include "shown_setting.h"
#include "state_answers.h"

namespace ot3::network {

namespace {

using settings::Id;

// Functions marked noinline keep their stack frames apart, so that the frames of an answer do not add up in one.

constexpr std::uint32_t kPercent = 100;

[[gnu::noinline]] void write_memory(JsonPrinter& json, const MemoryReadings& memory) {
    constexpr std::uint32_t kBytesPerKib = 1024;
    json.whole("memFreeTotal", memory.free_bytes / kBytesPerKib);
    json.whole("memFreeLargest", memory.largest_block_bytes / kBytesPerKib);
    json.whole("memFreeSmallest", memory.lowest_free_bytes / kBytesPerKib);
    const std::uint32_t whole_share =
        memory.free_bytes == 0 ? kPercent : (memory.largest_block_bytes * kPercent) / memory.free_bytes;
    json.text("memFrag", number_text(kPercent - whole_share).add("%").view());
}

std::string_view text_of(RoomSensorReadings::Health health) {
    switch (health) {
        case RoomSensorReadings::Health::Good:
            return "OK";
        case RoomSensorReadings::Health::Warning:
            return "WARNING";
        case RoomSensorReadings::Health::Failed:
            return "FAILED";
        case RoomSensorReadings::Health::Waiting:
            break;
    }
    return "Waiting...";
}

[[gnu::noinline]] void write_battery(JsonPrinter& json, const BluetoothReadings& sensor) {
    constexpr std::size_t kLongestBattery = 24;
    ShortText<kLongestBattery> text;
    if (sensor.battery_mv.has_value()) {
        text.add(number_text(std::uint32_t{*sensor.battery_mv}).view()).add("mV");
    }
    if (sensor.battery_percent.has_value()) {
        text.add(text.view().empty() ? "" : "; ").add(number_text(std::uint32_t{*sensor.battery_percent}).view());
        text.add("%");
    }
    json.text("bleSensorBatt", text.view().empty() ? "--" : text.view());
}

[[gnu::noinline]] void write_room_sensor(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    json.text("sensorType", settings::room_source_name(settings));
    json.text("sensorState", text_of(readings.room_sensor.health));
    json.whole("sensorLastSeen", readings.room_sensor.last_seen_s);
    write_fallback(json, readings.room_sensor);
    if (readings.room_sensor.builtin_c.has_value()) {  // ours (F04), only beside another source
        json.number("SensorInt", *readings.room_sensor.builtin_c);
    }
    json.whole("bleSensorRssi", readings.bluetooth.signal_dbm);
    write_battery(json, readings.bluetooth);
    json.text("bleSensorLoss", readings.bluetooth.loss);
    if (readings.bluetooth.repeats_itself) {  // ours (F12); without this fault the answer is that of the original
        json.flag("thermometerRepeats", true);
    }
    if (readings.wifi.connected) {
        json.whole("wifiRssi", readings.wifi.signal_dbm);
    }
}

[[gnu::noinline]] void write_error(JsonPrinter& json, const Readings& readings) {
    json.text("uiError", error_text(readings).text());
}

[[gnu::noinline]] void write_boiler_values(JsonPrinter& json, const Settings& settings, const BoilerReadings& boiler) {
    const link::BoilerModel& model = boiler.model;
    json.whole("memberIdBoiler", model.member_id);
    json.number("chWaterPressure", link::told_number(model.pressure_bar));
    json.number("dhw2Temperature", link::told_number(model.dhw2_c));
    json.number("outsideTemperature", link::told_number(model.outside_c) + offset_k(settings.get<Id::ExtSensOffs>()));
    json.whole_if_known("exhaustTemperature", link::told_exhaust_c(model, boiler.is_lost));
    if (model.exhaust_needs_switch) {  // ours; for other boilers the answer is that of the original
        json.flag("exhaustNeedsSwitch", true);
    }
    json.whole("faultCode", model.oem_fault);
    json.text("faultFlags", BoilerFaults(model.fault_flags).text());
    json.number("remoteOverride", boiler.remote_target_c);
    json.whole("remoteOverrideFn", boiler.remote_function);
    json.text("otErrStats", boiler.error_statistics);
}

/// Ours (F15): the original asks the STM32 and drops the answer. All of it is `null` if there was none.
[[gnu::noinline]] void write_chip(JsonPrinter& json, const std::optional<ChipReadings>& chip) {
    const ChipReadings known = chip.value_or(ChipReadings{});
    const auto write = [&](std::string_view name, std::uint32_t value) {
        if (chip.has_value()) {
            json.whole(name, value);
        } else {
            json.number(name, kUnknown);
        }
    };
    write("chipProgram", known.program_version);
    write("chipBoard", known.board_revision);
    write("chipCpu", known.cpu_version);
    write("chipUptimeRaw", known.raw_uptime);
}

/// Ours (F13): whether it has stopped answering, and how often it was restarted for that.
[[gnu::noinline]] void write_chip_restarts(JsonPrinter& json, const ChipRestartReadings& restarts) {
    constexpr std::string_view kLast = "chipRestartedAgo";
    json.flag("chipSilent", restarts.is_silent);
    json.whole("chipRestarts", restarts.count);
    if (restarts.count > 0) {
        json.whole(kLast, restarts.last_s_ago);
    } else {
        json.number(kLast, kUnknown);
    }
}

[[gnu::noinline]] void write_wired_sensor(JsonPrinter& json, const OutsideSourceReadings& sensor) {
    json.number("onewireTemp", sensor.temperature_c);
    json.whole("onewireLastSeen", sensor.last_seen_s);
    json.flag("onewireConnected", sensor.connected);
    json.flag("onewireWarning", sensor.warning);
}

[[gnu::noinline]] void write_pushed_value(JsonPrinter& json, const OutsideSourceReadings& value) {
    json.number("mqttOutTemp", value.temperature_c);
    json.whole("mqttOutLastSeen", value.last_seen_s);
    json.flag("mqttOutConnected", value.connected);
}

struct ServiceNames {
    std::string_view enabled;
    std::string_view connected;
    std::string_view temperature;
    std::string_view feels_like;
    std::string_view last_seen;
};
constexpr ServiceNames kDiyless = {
    "diylessOutEnabled", "diylessOutConnected", "diylessOutTemp", "diylessOutTempFeelsLike", "diylessOutLastSeen",
};
constexpr ServiceNames kWeatherApi = {
    "weatherapiEnabled", "weatherapiConnected", "weatherapiTemp", "weatherapiTempFeelsLike", "weatherapiLastSeen",
};
constexpr ServiceNames kOpenWeatherMap = {
    "openWeatherMapEnabled",       "openWeatherMapConnected", "openWeatherMapTemp",
    "openWeatherMapTempFeelsLike", "openWeatherMapLastSeen",
};

[[gnu::noinline]] void write_service(JsonPrinter& json, const ServiceNames& names,
                                     const OutsideSourceReadings& service) {
    json.flag(names.enabled, service.enabled);
    json.flag(names.connected, service.connected);
    json.number(names.temperature, service.temperature_c);
    json.number(names.feels_like, service.feels_like_c);
    json.whole(names.last_seen, service.last_seen_s);
}

std::string_view text_of(control::CurveOutside::Origin origin) {
    switch (origin) {
        case control::CurveOutside::Origin::Live:
            return "live";
        case control::CurveOutside::Origin::Last:
            return "last";
        case control::CurveOutside::Origin::Assumed:
            return "assumed";
        case control::CurveOutside::Origin::None:
            break;
    }
    return "none";
}

/// Ours: what the heating curve works with, so that the page can say it while `outsideTemp` is unknown.
[[gnu::noinline]] void write_curve_outside(JsonPrinter& json, const control::CurveOutside& outside) {
    json.number("curveOutsideTemp", outside.value_c);
    json.text("curveOutsideState", text_of(outside.origin));
}

/// The three values that 3.0.0 lacks in `/system-status` (B44, B45).
[[gnu::noinline]] void write_flow(JsonPrinter& json, const Readings& readings) {
    json.number("chTarget", readings.boiler.flow_target_c);
    json.number("chTemp", link::told_number(readings.boiler.model.flow_c));
    json.number("outsideTemp", readings.outside.selected_c);
}

[[gnu::noinline]] void write_found(JsonPrinter& json, const sensors::FoundThermometer& device) {
    const sensors::BleAddressText address = sensors::to_text(device.address);
    json.open_object();
    json.text("Address", std::string_view(address.data(), address.size()));
    json.number("Temperature", device.values.temperature_c);
    json.whole("Humid", device.values.humidity_percent);
    json.whole("BatteryLevel", device.values.battery_percent);
    json.whole("BatteryMv", device.values.battery_mv);
    json.whole("Rssi", device.rssi_dbm);
    json.close_object();
}

/// `notSaved`: what is in use, but lost at the next start. The original has nothing here.
void write_not_stored(JsonPrinter& json, const Readings& readings) {
    if (readings.wifi.is_kept && readings.not_stored.none()) {
        return;
    }
    json.open_list("notSaved");
    if (!readings.wifi.is_kept) {
        json.text("wifi");
    }
    for (const settings::Row& row : settings::kTable) {
        if (readings.not_stored[settings::index_of(row.id)]) {
            json.text(settings::config_name(row.id));
        }
    }
    json.close_list();
}

/// Both are `null` if no point will act. The original has nothing here.
void write_next_point(JsonPrinter& json, const std::optional<NextPointReadings>& next) {
    constexpr std::string_view kTime = "nextPointTime";
    if (next.has_value()) {
        json.text(kTime, next->time);
    } else {
        json.number(kTime, kUnknown);
    }
    json.number("nextPointSetpoint", next.has_value() ? next->setpoint_c : kUnknown);
}

/// What `/system-status` and `/system-data` have in common.
void write_status(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    const link::BoilerModel& boiler = readings.boiler.model;
    json.text("fwVersion", readings.firmware_version);
    write_memory(json, readings.memory);
    json.whole_if_known("boilerUpper", link::told_ch_upper_c(boiler));
    json.whole("relModLevel", boiler.modulation_percent);
    json.flag("flameOn", boiler.flame);
    json.whole_if_known("boilerMax", link::told_max_ch_setpoint_c(boiler));
    json.text("nvsStatus", readings.storage_works ? "OK" : "FAILED");
    write_not_stored(json, readings);
    json.text("otStatus", text_of(readings.boiler.connection));
    write_room_sensor(json, settings, readings);
    write_error(json, readings);
    json.text("time", readings.local_time.empty() ? "--:--:--" : readings.local_time);
    json.whole("uptime", readings.uptime_s);
    if (!readings.restart_reason.empty()) {  // ours; without a crash the answer is that of the original
        json.text("restartReason", readings.restart_reason);
    }
    if (readings.reduced_start.active) {  // ours, likewise only then
        json.flag("reducedStart", true);
        json.whole("reducedMin", readings.reduced_start.minutes_left);
    }
    json.number("pidIntegralCurrent", readings.integral);
    write_boiler_values(json, settings, readings.boiler);
    write_chip(json, readings.chip);
    write_chip_restarts(json, readings.chip_restarts);
    write_flow(json, readings);
    write_curve_outside(json, readings.outside.curve);
    write_next_point(json, readings.next_point);
}

}  // namespace

void write_scan_results(JsonPrinter& json, const Settings& /*settings*/, const Readings& readings) {
    const ScanReadings& scan = readings.bluetooth_scan;
    json.flag("scanning", scan.running);
    json.flag("empty", scan.found.empty());
    if (scan.found.empty()) {
        return;
    }
    json.open_list("devices");
    for (const sensors::FoundThermometer& device : scan.found) {
        write_found(json, device);
    }
    json.close_list();
}

void write_wifi_state(JsonPrinter& json, const Settings& /*settings*/, const Readings& readings) {
    const WifiReadings& wifi = readings.wifi;
    json.text("ssid", wifi.name);
    json.whole("rssi", wifi.signal_dbm);
    json.text("ip", wifi.address);
    json.text("host", wifi.host_name);
    json.text("apSsid", wifi.setup_name);
    json.flag("setupMode", wifi.in_setup);
    json.flag("connected", wifi.connected);
}

void write_system_status(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    write_status(json, settings, readings);
    write_burner_now(json, readings);
}

void write_system_data(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    constexpr auto kSettings = std::to_array<ShownSetting>({
        {"chMax", Id::ChLimit},
        {"chMin", Id::ChMin},
        {"heatOnSensorFailure", Id::HeatSensFail},
        {"sensorFailureSp", Id::SensorFailSp},
    });
    constexpr auto kBoilerSettings = std::to_array<ShownSetting>({
        {"memberId", Id::MemberId},
        {"maxRelModLevel", Id::ModLevel},
        {"loopMaxRelModLevel", Id::LoopMaxModLvl},
    });
    write_status(json, settings, readings);
    for (const ShownSetting& field : kSettings) {
        write_setting(json, settings, field);
    }
    json.number("pidIntegral", readings.integral);
    for (const ShownSetting& field : kBoilerSettings) {
        write_setting(json, settings, field);
    }
}

void write_thermostat_state(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    const OutsideReadings& outside = readings.outside;
    write_flow(json, readings);
    json.number("outsideOtTemp",
                link::told_number(readings.boiler.model.outside_c) + offset_k(settings.get<Id::ExtSensOffs>()));
    write_wired_sensor(json, outside.wired);
    write_pushed_value(json, outside.pushed);
    write_service(json, kDiyless, outside.diyless);
    write_service(json, kWeatherApi, outside.weather_api);
    write_service(json, kOpenWeatherMap, outside.open_weather_map);
    write_curve_outside(json, outside.curve);
    json.number("pidFloorInUse", readings.pid_floor_c);  // ours (F10)
}

}  // namespace ot3::network
