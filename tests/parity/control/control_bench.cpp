#include "control_bench.h"

#include <algorithm>
#include <functional>
#include <map>
#include <stdexcept>

#include "../ot_boiler_word.h"
#include "ot3/integral_store.h"

namespace ot3::test {

using control::ControlSettings;

control::HeatingMode mode_from_name(const std::string& name) {
    static const std::map<std::string, control::HeatingMode> modes{{"off", control::HeatingMode::Off},
                                                                   {"heat", control::HeatingMode::Heat},
                                                                   {"manual", control::HeatingMode::Manual},
                                                                   {"cool", control::HeatingMode::Cool}};
    return modes.at(name);
}

std::uint32_t raw_from_temperature(double temperature_c) {
    return static_cast<std::uint32_t>(std::lround((temperature_c + 50.0) / 200.0 * 1048576.0));
}

Bench::Bench(const Deviations& deviations, std::uint32_t start_ms)
    : clock_ms(start_ms), sensors(deviations), boiler(deviations, start_ms, {}) {}

void Bench::pass(const json::Value& events, std::uint32_t default_dt_ms) {
    const json::Value* dt = events.find("dt");
    clock_ms += dt != nullptr ? dt->integer<std::uint32_t>() : default_dt_ms;
    apply(events);
    settings_pass();
    control_step();
}

void Bench::apply(const json::Value& events) {
    for (const auto& [name, value] : events.members()) {
        if (name == "set") {
            for (const auto& [setting, setting_value] : value.members()) {
                apply_setting(setting, setting_value);
            }
            settings_changed = true;
        } else if (name == "mode") {
            settings.heating.mode = mode_from_name(value.text());
            settings_changed = true;
        } else if (name == "dhw") {
            settings.hot_water.enabled = value.text() == "water";
            settings_changed = true;
        } else if (name == "aht") {
            builtin.raw.reset();
            if (value.type() == json::Value::Type::Array) {
                builtin.raw = raw_from_temperature(value[0].number());
            }
        } else if (name == "external") {
            sensors.external().report(clock_ms, float_of(value));
        } else if (name != "dt" && name != "each" && name != "answers" && name != "room" && name != "outside" &&
                   name != "integral") {
            throw std::runtime_error("unknown event " + name);
        }
    }
    if (const json::Value* answers = events.find("answers")) {
        for (const json::Value& answer : answers->items()) {
            this->answer(static_cast<link::MessageType>(answer[0].integer<unsigned>()),
                         answer[1].integer<std::uint8_t>(), answer[2].integer<std::uint16_t>());
        }
    }
    if (const json::Value* room = events.find("room")) {
        (void)sensors.pushed_room().push(clock_ms, float_of(*room));
    }
    if (const json::Value* outside = events.find("outside")) {
        (void)sensors.pushed_outside().push(clock_ms, float_of(*outside));
    }
    if (const json::Value* integral = events.find("integral")) {
        const float value = float_of(*integral);
        if (control::owner_by_size(value) == control::IntegralOwner::Pid) {
            boiler.restore_integral({.value = value, .owner = control::IntegralOwner::Pid}, hybrid);
        }
    }
}

void Bench::settings_pass() {
    const control::SourceReadings readings{.ble = {}, .boiler = boiler.outside()};
    (void)sensors.run(clock_ms, settings, settings_changed, readings, builtin);
    settings_changed = false;
}

void Bench::control_step() {
    (void)boiler.pass(clock_ms, sensors.orders(), {}, hybrid);
}

void Bench::answer(link::MessageType type, std::uint8_t data_id, std::uint16_t data) {
    (void)boiler.take_answer(clock_ms,
                             {.word = boiler_word(type, data_id, data), .status = link::answer_status::kSuccess});
}

std::uint32_t Bench::wait_ms() const {
    constexpr std::uint32_t kLongestMs = 500;
    constexpr std::uint32_t kPeriodMs = 1000;
    return std::min({boiler.link().presence.last_answer_ms() + kLongestMs - clock_ms,
                     boiler.link().last_control_ms + kPeriodMs - clock_ms, kLongestMs});
}

void Bench::compare(const json::Value& row, std::size_t first_column, Comparison& comparison) {
    std::size_t column = first_column;
    const control::Orders& orders = sensors.orders();
    const auto next = [&]() -> const json::Value& { return row[column++]; };
    comparison.same("room used", next(), orders.room.raw_c);
    comparison.same("room valid", next(), orders.room.valid);
    comparison.same("room ready", next(), orders.room.ready);
    comparison.same("room error", next(), orders.room.failed);
    comparison.same("outside", next(), orders.outside_c);
    comparison.same("target", next(), boiler.link().room_target.target_c());
    comparison.same("filtered room", next(), controller().room().value());
    comparison.same("integral", next(), controller().pid().integral());
    comparison.same("on/off state", next(), controller().band().heating());
    comparison.same("flow setpoint", next(), controller().flow_setpoint());
    comparison.same("CH bit", next(), requests().heating);
    comparison.same("status byte", next(), status());
    comparison.same("DHW setpoint", next(), boiler.link().settings.dhw_setpoint_c);
}

void Bench::apply_setting(const std::string& name, const json::Value& value) {
    using Setter = std::function<void(ControlSettings&, const json::Value&)>;
    const auto number = [](auto member) -> Setter {
        return [member](ControlSettings& target, const json::Value& source) { member(target) = float_of(source); };
    };
    static const std::map<std::string, Setter> setters{
        {"algo",
         [](auto& s, const auto& v) {
             s.heating.algorithm = static_cast<control::Algorithm>(v.template integer<int>());
         }},
        {"roomSource",
         [](auto& s, const auto& v) {
             s.sensors.room_source = static_cast<control::RoomSource>(v.template integer<int>());
         }},
        {"outSource",
         [](auto& s, const auto& v) {
             s.sensors.outside_source = static_cast<control::OutsideSource>(v.template integer<int>());
         }},
        {"extOffset",
         [](auto& s, const auto& v) {
             s.sensors.outside_offset_steps = static_cast<std::int8_t>(v.template integer<int>());
         }},
        {"heatOnSensorFail", [](auto& s, const auto& v) { s.heating.heat_on_sensor_failure = v.number() != 0; }},
        {"roomSp", number([](ControlSettings& s) -> float& { return s.heating.room_setpoint_c; })},
        {"pidKp", number([](ControlSettings& s) -> float& { return s.heating.pid.kp; })},
        {"pidKi", number([](ControlSettings& s) -> float& { return s.heating.pid.ki; })},
        {"chMin", number([](ControlSettings& s) -> float& { return s.heating.ch_min_c; })},
        {"chMax", number([](ControlSettings& s) -> float& { return s.heating.ch_max_c; })},
        {"manualSp", number([](ControlSettings& s) -> float& { return s.heating.manual_setpoint_c; })},
        {"sensorFailSp", number([](ControlSettings& s) -> float& { return s.heating.sensor_failure_setpoint_c; })},
        {"dhwSp", number([](ControlSettings& s) -> float& { return s.hot_water.setpoint_c; })},
        {"hysteresisTop", number([](ControlSettings& s) -> float& { return s.heating.band.top_k; })},
        {"hysteresisBot", number([](ControlSettings& s) -> float& { return s.heating.band.bottom_k; })},
        {"curveOffset", number([](ControlSettings& s) -> float& { return s.heating.band.curve_offset_c; })},
        {"curveSlope", number([](ControlSettings& s) -> float& { return s.heating.band.curve_slope; })},
        {"roomTempFilter", number([](ControlSettings& s) -> float& { return s.heating.room_filter_factor; })},
    };
    setters.at(name)(settings, value);
}

std::string word_with(std::uint8_t data_id, const link::RequestValues& values) {
    link::RequestHistory history;
    return hex_word(link::build_word(data_id, values, true, history));
}

std::string hex_word(std::uint32_t word) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::string text;
    for (int shift = 28; shift >= 0; shift -= 4) {
        text += kDigits[(word >> static_cast<unsigned>(shift)) & 0xFU];
    }
    return text;
}

}  // namespace ot3::test
