#include "ot3/mqtt_state.h"

#include <bit>
#include <cmath>
#include <cstdint>

#include "ot3/boiler_faults.h"
#include "ot3/control_settings.h"
#include "ot3/heating_action.h"
#include "ot3/json_reader.h"
#include "ot3/mqtt_burner.h"
#include "ot3/mqtt_entities.h"
#include "ot3/mqtt_hold.h"
#include "ot3/mqtt_text.h"
#include "ot3/ot_exhaust.h"

namespace ot3::mqtt {

namespace {

using settings::Id;
using settings::Settings;

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

/// The value of a setting that is a number or a flag.
[[gnu::noinline]] void write_setting(JsonWriter& json, std::string_view name, const Settings& settings, Id id) {
    const settings::Value value = settings.value(id);
    json.name(name);
    if (const float* const number = std::get_if<float>(&value)) {
        json.number(*number);
    } else if (const std::uint8_t* const byte = std::get_if<std::uint8_t>(&value)) {
        json.whole(*byte);
    } else {
        json.flag(value == settings::Value(true));
    }
}

template <typename Whole>
[[gnu::noinline]] void whole_or_null(JsonWriter& value, const std::optional<Whole>& number) {
    if (number.has_value()) {
        value.whole(*number);
    } else {
        value.null();
    }
}

/// The values that come from the boiler. While it does not answer each of them is null, or an empty text as in the
/// original (B55).
class BoilerSection {
public:
    BoilerSection(JsonWriter& json, bool lost, const MqttDeviations& fixes)
        : json_(&json), lost_(lost), lost_is_null_(fixes.lost_values_are_null) {}

    [[gnu::noinline]] void flag(std::string_view name, bool value) {
        if (begins(name)) {
            json_->flag(value);
        }
    }
    [[gnu::noinline]] void whole(std::string_view name, std::int64_t value) {
        if (begins(name)) {
            json_->whole(value);
        }
    }
    /// Null for a value that is not known although the boiler answers.
    [[gnu::noinline]] void whole_if_known(std::string_view name, const std::optional<std::int16_t>& value) {
        if (begins(name)) {
            whole_or_null(*json_, value);
        }
    }
    [[gnu::noinline]] void text(std::string_view name, std::string_view value) {
        if (begins(name)) {
            json_->text(value);
        }
    }
    [[gnu::noinline]] void measured(std::string_view name, const link::BoilerValue& from, float offset = 0.0F) {
        if (begins(name)) {
            json_->number(link::told_number(from) + offset);
        }
    }
    /// The number as a text with one decimal.
    [[gnu::noinline]] void measured_text(std::string_view name, const link::BoilerValue& from) {
        if (begins(name)) {
            json_->tenths_text(link::told_number(from));
        }
    }
    /// What is being done. `off` does not depend on the boiler.
    [[gnu::noinline]] void action(std::string_view name, std::string_view value) {
        if (value == "off") {
            json_->name(name).text(value);
        } else {
            text(name, value);
        }
    }

private:
    /// True if a value has to follow.
    [[gnu::noinline]] bool begins(std::string_view name) {
        json_->name(name);
        if (lost_ && lost_is_null_) {
            json_->null();
        } else if (lost_) {
            json_->text("");
        }
        return !lost_;
    }

    JsonWriter* json_;
    bool lost_;
    bool lost_is_null_;
};

[[gnu::noinline]] bool is_one_of(std::string_view mode, std::string_view first, std::string_view second) {
    return mode == first || mode == second;
}

[[gnu::noinline]] bool is_hot_water_on(const Settings& settings) {
    return settings.get<Id::DhwMode>() == "water";
}

/// The names are misleading: `temperatureRaw` is the filtered value. The original leaves it out when it is exactly 0.
[[gnu::noinline]] void write_room(JsonWriter& json, const LiveValues& live) {
    const bool is_known = live.room.ready && !live.room.failed;
    json.name("temperature").number(is_known ? live.room.raw_c : kNoTemperature);
    if (!is_known) {
        json.name("temperatureRaw").null();
    } else if (live.room_filtered_c != 0.0F && !std::isnan(live.room_filtered_c)) {
        json.name("temperatureRaw").number(live.room_filtered_c);
    }
}

[[gnu::noinline]] bool is_mode(const Settings& settings, std::string_view mode) {
    return settings.get<Id::ChMode>() == mode;
}

// Home Assistant sees two climate entities: one for the room and one for the mode manual. Only one of them is on.

[[gnu::noinline]] void write_room_mode(JsonWriter& json, std::string_view mode) {
    json.name("mode").text(is_one_of(mode, "heat", "cool") ? mode : "off");
}

[[gnu::noinline]] void write_manual_mode(JsonWriter& json, const Settings& settings) {
    write_setting(json, "targetTemperature_manual", settings, Id::ManualSetpoint);
    json.name("mode_manual").text(is_mode(settings, "manual") ? "heat" : "off");
    json.name("CHEnabled").flag(is_mode(settings, "heat"));
}

[[gnu::noinline]] void write_actions(BoilerSection& boiler, const Settings& settings, const LiveValues& live) {
    const LinkNow now{.boiler_lost = live.boiler_lost, .cooling_requested = live.cooling_requested};
    const std::string_view heating = heating_action(settings.get<Id::ChMode>(), live.boiler, now);
    boiler.action("action", heating);
    boiler.action("action_manual", heating);
    boiler.action("DHWAction", hot_water_action(settings.get<Id::DhwMode>(), live.boiler, now));
}

[[gnu::noinline]] void write_heating_circuit(BoilerSection& boiler, const link::BoilerModel& from) {
    boiler.flag("CHState", from.ch_active);
    boiler.measured("CHTemperature", from.flow_c);
    boiler.measured("CHPressure", from.pressure_bar);
    boiler.measured("CHRetTemp", from.return_c);
}

[[gnu::noinline]] void write_hot_water(BoilerSection& boiler, const link::BoilerModel& from) {
    boiler.flag("DHWState", from.dhw_active);
    boiler.measured_text("temperature_manual", from.flow_c);
    boiler.measured("DHWTemperature", from.dhw_c);
    boiler.measured("DHW2Temperature", from.dhw2_c);
}

/// The value of ID 27 with the offset of the user, as the control takes it.
[[gnu::noinline]] void write_outside(BoilerSection& boiler, const link::BoilerModel& from, const Settings& settings) {
    constexpr float kOffsetStepK = 0.05F;
    const auto offset_steps = std::bit_cast<std::int8_t>(settings.get<Id::ExtSensOffs>());
    boiler.measured("OtOutsideTemp", from.outside_c, static_cast<float>(offset_steps) * kOffsetStepK);
}

[[gnu::noinline]] void write_burner(BoilerSection& boiler, const LiveValues& live) {
    const link::BoilerModel& from = live.boiler;
    boiler.whole_if_known("ExhaustTemp", link::told_exhaust_c(from, live.boiler_lost));
    boiler.flag("FlameState", from.flame);
    boiler.whole("FlameLevel", from.modulation_percent);
}

[[gnu::noinline]] void write_faults(BoilerSection& boiler, const link::BoilerModel& from) {
    boiler.flag("FaultState", from.fault);
    boiler.whole("FaultCode", from.oem_fault);
    boiler.text("FaultFlags", BoilerFaults(from.fault_flags).text());
    boiler.flag("DiagnosticState", from.diagnostic);
}

[[gnu::noinline]] void write_boiler(JsonWriter& json, const Settings& settings, const LiveValues& live,
                                    const MqttDeviations& fixes) {
    BoilerSection boiler(json, live.boiler_lost, fixes);
    write_actions(boiler, settings, live);
    write_heating_circuit(boiler, live.boiler);
    write_hot_water(boiler, live.boiler);
    write_outside(boiler, live.boiler, settings);
    write_burner(boiler, live);
    write_faults(boiler, live.boiler);
}

[[gnu::noinline]] void write_id(JsonWriter& json, const DeviceId& id) {
    json.name("idx").joined_text("diyless_", id.text(), "", "");
}

[[gnu::noinline]] void write_flow(JsonWriter& json, const LiveValues& live) {
    json.name("OutsideTemp").number(live.outside_c);
    json.name("CHSetpoint").number(live.flow_setpoint_c);
}

/// Signed in the original: 200 is told as -56.
[[gnu::noinline]] void write_limit(JsonWriter& json, std::string_view name, const std::optional<std::uint8_t>& told_c) {
    json.name(name);
    told_c.has_value() ? json.whole(std::bit_cast<std::int8_t>(*told_c)) : json.null();
}

[[gnu::noinline]] void write_flow_limits(JsonWriter& json, const Settings& settings, const link::BoilerModel& boiler) {
    write_setting(json, "chMin", settings, Id::ChMin);
    write_setting(json, "chMax", settings, Id::ChLimit);
    write_limit(json, "chBoilerUpper", link::told_ch_upper_c(boiler));
    write_limit(json, "chBoilerMax", link::told_max_ch_setpoint_c(boiler));
}

[[gnu::noinline]] void write_hot_water_settings(JsonWriter& json, const Settings& settings) {
    const bool is_on = is_hot_water_on(settings);
    json.name("DHWMode").text(is_on ? "heat" : "off");
    json.name("DHWEnabled").flag(is_on);
    write_setting(json, "DHWSetpoint", settings, Id::DhwSp);
}

[[gnu::noinline]] void write_integral(JsonWriter& json, const LiveValues& live) {
    json.name("IntegralTerm");
    if (live.integral.has_value()) {
        json.number(*live.integral);
    } else {
        json.text("");
    }
    json.name("IntegralTermRestored").flag(live.integral_restored);
}

[[gnu::noinline]] void write_health(JsonWriter& json, const LiveValues& live, bool first_after_start) {
    json.name("SensorReady").flag(live.room.ready);
    json.name("SensorError").flag(live.room.failed);
    json.name("OTConnLoss").flag(live.boiler_lost);
    json.name("OTConnState").flag(!live.boiler_lost);
    if (first_after_start) {
        json.name("BoardReset").flag(true);
    }
    if (live.wired_c.has_value()) {
        json.name("SensorExt").number(*live.wired_c);
    }
    if (live.builtin_c.has_value()) {
        json.name("SensorInt").number(*live.builtin_c);
    }
}

/// All null without a current value.
[[gnu::noinline]] void write_bluetooth(JsonWriter& json, const std::optional<BluetoothReport>& report) {
    const bool is_known = report.has_value() && report->connected;
    const BluetoothReport values = is_known ? *report : kNoBluetooth;
    whole_or_null(json.name("bleBatt"), values.battery_mv);
    whole_or_null(json.name("bleBattLevel"), values.battery_percent);
    whole_or_null(json.name("bleHumidity"), values.humidity_percent);
    json.name("bleTemp").number(values.temperature_c);
    whole_or_null(json.name("blePacketLossRatio"), values.packet_loss_percent);
    whole_or_null(json.name("bleRssi"), values.rssi_dbm);
    whole_or_null(json.name("bleLastSeen"), values.last_seen_s);
}

bool is_told(const SourceReport& source) {
    return source.selected && source.connected;
}

/// The values are only told of a selected source with a current value; ConnState is never false.
[[gnu::noinline]] void write_source(JsonWriter& json, std::string_view name, const SourceReport& source) {
    json.joined_name(name, "State").flag(source.selected);
    json.joined_name(name, "ConnState");
    if (is_told(source)) {
        json.flag(true);
    } else {
        json.null();
    }
    json.joined_name(name, "Temp").number(is_told(source) ? source.temperature_c : kNoTemperature);
}

[[gnu::noinline]] void write_source_with_age(JsonWriter& json, std::string_view name, const SourceReport& source) {
    write_source(json, name, source);
    whole_or_null(json.joined_name(name, "LastSeen"), is_told(source) ? source.last_seen_s : std::nullopt);
}

[[gnu::noinline]] void write_sources(JsonWriter& json, const LiveValues& live) {
    write_source_with_age(json, "mqttSen", live.pushed_room);
    write_source(json, "intSen", live.builtin);
    write_source_with_age(json, "stmExtSen", live.wired);
    write_source_with_age(json, "mqttOutSen", live.pushed_outside);
    write_source_with_age(json, "diylessOutSen", live.diyless);
    write_source_with_age(json, "openWeatherMapOutSen", live.open_weather_map);
    write_source_with_age(json, "weatherApiOutSen", live.weather_api);
}

[[gnu::noinline]] void write_display(JsonWriter& json, const Settings& settings, const DisplayReport& display) {
    write_setting(json, "dispOnLvl", settings, Id::DispActBright);
    write_setting(json, "dispDimLvl", settings, Id::DispDimBright);
    json.name("dispCurrLvl").whole(display.level);
    json.name("dispLit").flag(display.lit);
    json.name("dispDim").flag(display.dimmed);
    json.name("ambLight").whole(display.ambient_light);
}

/// As on the web page (spec 03c, `curveOutsideState`).
std::string_view text_of(control::CurveOutside::Origin origin) {
    using Origin = control::CurveOutside::Origin;
    switch (origin) {
        case Origin::Live:
            return "live";
        case Origin::Last:
            return "last";
        case Origin::Assumed:
            return "assumed";
        case Origin::None:
            break;
    }
    return "none";
}

[[gnu::noinline]] void write_curve_outside(JsonWriter& json, control::CurveOutside::Origin origin) {
    json.name(kCurveOutsideKey).text(text_of(origin));
}

[[gnu::noinline]] void write_device(JsonWriter& json, const LiveValues& live) {
    json.name("uptime").whole(live.uptime_s);
    if (live.wifi_rssi_dbm.has_value()) {
        json.name("WiFiRssi").whole(*live.wifi_rssi_dbm);
    }
}

[[gnu::noinline]] JsonValue schedule_to_send(const Settings& settings) {
    constexpr JsonValue kEmpty{.type = JsonValue::Type::Object, .raw = "{}"};
    JsonCursor cursor(settings.get<Id::Schedule>(), JsonReading::AsTheOriginal);
    const JsonValue stored = cursor.value();
    return cursor.broken() || stored.type == JsonValue::Type::Text ? kEmpty : stored;
}

}  // namespace

[[gnu::noinline]] bool tells_outside_fallback(const Settings& settings, const MqttDeviations& fixes) {
    const auto source = static_cast<control::OutsideSource>(settings.get<Id::OutTempSrc>());
    const auto algorithm = static_cast<control::Algorithm>(settings.get<Id::HeatingAlgo>());
    return fixes.outside_fallback_told && algorithm == control::Algorithm::Curve && control::has_substitute(source);
}

std::optional<std::string_view> write_state(const DeviceId& id, const Settings& settings, const LiveValues& live,
                                            bool first_after_start, const MqttDeviations& fixes,
                                            std::span<char> buffer) {
    JsonWriter json(buffer);
    json.open('{');
    write_id(json, id);
    write_room(json, live);
    write_setting(json, "targetTemperature", settings, Id::RoomSp);
    write_room_mode(json, settings.get<Id::ChMode>());
    write_manual_mode(json, settings);
    write_boiler(json, settings, live, fixes);
    write_flow(json, live);
    write_flow_limits(json, settings, live.boiler);
    write_hot_water_settings(json, settings);
    write_integral(json, live);
    write_health(json, live, first_after_start);
    write_bluetooth(json, live.bluetooth);
    write_sources(json, live);
    write_display(json, settings, live.display);
    write_device(json, live);
    write_setting(json, "scheduleEnabled", settings, Id::ScheduleEn);
    if (fixes.boost_from_mqtt) {
        write_hold(json, live.hold);
    }
    if (settings.get<Id::SensorFallback>()) {
        json.name(kFallbackKey).flag(live.room_fallback);
    }
    if (tells_outside_fallback(settings, fixes)) {
        write_curve_outside(json, live.curve_outside);
    }
    if (live.burner.is_on) {
        write_burner_protection(json, live.burner, live.burner_times);
    }
    json.close('}');
    return json.result();
}

std::optional<std::string_view> write_schedule(const Settings& settings, std::span<char> buffer) {
    JsonWriter json(buffer);
    json.open('{');
    write_setting(json, "skd_en", settings, Id::ScheduleEn);
    json.name("skd").copy(schedule_to_send(settings));
    json.close('}');
    return json.result();
}

}  // namespace ot3::mqtt
