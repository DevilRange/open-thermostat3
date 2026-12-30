#include "ot_fixture.h"

#include <cmath>
#include <functional>
#include <optional>
#include <span>

#include "ot3/ot_frame.h"

namespace ot3::test {

namespace {

using Setter = std::function<void(Fixture&, const json::Value&)>;

constexpr std::uint32_t kMsPerMinute = 60'000;

void set_flag(bool& target, const json::Value& value) {
    target = flag_of(value);
}

template <typename Integer>
void set_integer(Integer& target, const json::Value& value) {
    target = value.integer<Integer>();
}

void set_boost_end(Fixture& fixture, const json::Value& value) {
    const std::uint32_t end_ms = value.integer<std::uint32_t>();
    fixture.link.dhw_boost.start(end_ms - kMsPerMinute, 1, fixture.link.dhw_boost.temperature_c());
}

void set_boost_temperature(Fixture& fixture, const json::Value& value) {
    const std::uint32_t end_ms = fixture.link.dhw_boost.end_ms();
    fixture.link.dhw_boost.start(end_ms - kMsPerMinute, end_ms == 0 ? 0 : 1, single_or_nan(value));
}

void set_ch_limit_turn(Fixture& fixture, const json::Value& value) {
    if (fixture.link.ch_limit.is_write_turn() != flag_of(value)) {
        (void)fixture.link.ch_limit.next_value(0, fixture.link.boiler);
    }
}

/// Three equal values from the boiler make an override.
void set_override(Fixture& fixture, const json::Value& value) {
    for (int i = 0; i < 3; ++i) {
        fixture.link.room_target.on_remote_setpoint(single_or_nan(value));
    }
}

/// An override that the user has overruled.
void set_cancelled_override(Fixture& fixture, const json::Value& value) {
    link::RoomTarget target;
    for (int i = 0; i < 3; ++i) {
        target.on_remote_setpoint(single_or_nan(value));
    }
    target.on_override_function(1);
    (void)target.update(0.0F);
    (void)target.update(1.0F);
    target.on_override_function(0);
    target.on_remote_setpoint(-1.0F);
    fixture.link.room_target = target;
}

const std::map<std::string, Setter, std::less<>>& link_setters() {
    static const std::map<std::string, Setter, std::less<>> kSetters = {
        {"master_id", [](Fixture& f, const json::Value& v) { set_integer(f.link.settings.master_id, v); }},
        {"ch_max", [](Fixture& f, const json::Value& v) { set_integer(f.link.settings.max_ch_setpoint_c, v); }},
        {"max_modulation",
         [](Fixture& f, const json::Value& v) { set_integer(f.link.settings.max_modulation_percent, v); }},
        {"id14_loop", [](Fixture& f, const json::Value& v) { set_flag(f.link.settings.repeat_max_modulation, v); }},
        {"dhw_setpoint", [](Fixture& f, const json::Value& v) { f.link.settings.dhw_setpoint_c = single_or_nan(v); }},
        {"id14_sent", [](Fixture& f, const json::Value& v) { set_integer(f.link.history.max_modulation_sent, v); }},
        {"id57_toggle", set_ch_limit_turn},
        {"boost_end", set_boost_end},
        {"boost_temp", set_boost_temperature},
        {"override", set_override},
        {"override_cancelled", set_cancelled_override},
        {"override_function",
         [](Fixture& f, const json::Value& v) { f.link.room_target.on_override_function(v.integer<std::uint8_t>()); }},
        {"room_target", [](Fixture& f, const json::Value& v) { (void)f.link.room_target.update(single_or_nan(v)); }},
        {"last_valid", [](Fixture& f, const json::Value& v) { f.link.presence.on_answer(v.integer<std::uint32_t>()); }},
        {"caps", [](Fixture& f, const json::Value& v) { set_capability_letters(f.link.capabilities, v.text()); }},
    };
    return kSetters;
}

const std::map<std::string, Setter, std::less<>>& control_setters() {
    static const std::map<std::string, Setter, std::less<>> kSetters = {
        {"ch_enable", [](Fixture& f, const json::Value& v) { set_flag(f.control.inputs.mode.ch_enable, v); }},
        {"dhw_enable", [](Fixture& f, const json::Value& v) { set_flag(f.control.inputs.hot_water_enabled, v); }},
        {"manual_setpoint", [](Fixture& f, const json::Value& v) { f.control.manual_setpoint_c = single_or_nan(v); }},
        {"calibrating", [](Fixture& f, const json::Value& v) { set_flag(f.control.calibrating, v); }},
        {"cooling_mode", [](Fixture& f, const json::Value& v) { set_flag(f.control.inputs.mode.cooling, v); }},
        {"cooling_level", [](Fixture& f, const json::Value& v) { set_integer(f.control.cooling_level_percent, v); }},
        {"flow", [](Fixture& f, const json::Value& v) { f.control.inputs.flow_c = single_or_nan(v); }},
        {"room_filtered", [](Fixture& f, const json::Value& v) { f.control.room_filtered_c = single_or_nan(v); }},
    };
    return kSetters;
}

const std::map<std::string, Setter, std::less<>>& boiler_setters() {
    static const std::map<std::string, Setter, std::less<>> kSetters = {
        {"t_boiler", [](Fixture& f, const json::Value& v) { f.link.boiler.flow_c.value = single_or_nan(v); }},
        {"t_return", [](Fixture& f, const json::Value& v) { f.link.boiler.return_c.value = single_or_nan(v); }},
        {"t_dhw", [](Fixture& f, const json::Value& v) { f.link.boiler.dhw_c.value = single_or_nan(v); }},
        {"t_dhw2", [](Fixture& f, const json::Value& v) { f.link.boiler.dhw2_c.value = single_or_nan(v); }},
        {"t_outside", [](Fixture& f, const json::Value& v) { f.link.boiler.outside_c.value = single_or_nan(v); }},
        {"pressure", [](Fixture& f, const json::Value& v) { f.link.boiler.pressure_bar.value = single_or_nan(v); }},
        {"t_exhaust", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.exhaust_c, v); }},
        {"modulation", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.modulation_percent, v); }},
        {"burner_starts", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.burner_starts, v); }},
        {"burner_hours", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.burner_hours, v); }},
        {"fault_flags", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.fault_flags, v); }},
        {"oem_fault", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.oem_fault, v); }},
        {"max_tset", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.max_ch_setpoint_c, v); }},
        {"ch_upper", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.ch_upper_c, v); }},
        {"ch_lower", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.ch_lower_c, v); }},
        {"dhw_upper", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.dhw_upper_c, v); }},
        {"dhw_lower", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.dhw_lower_c, v); }},
        {"capacity", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.capacity_kw, v); }},
        {"min_modulation",
         [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.min_modulation_percent, v); }},
        {"product_type", [](Fixture& f, const json::Value& v) { set_integer(f.link.boiler.product_type, v); }},
        {"ot_version", [](Fixture& f, const json::Value& v) { f.link.boiler.protocol_version = single_or_nan(v); }},
        {"dhw_writable", [](Fixture& f, const json::Value& v) { set_flag(f.link.boiler.dhw_setpoint_writable, v); }},
        {"max_writable", [](Fixture& f, const json::Value& v) { set_flag(f.link.boiler.max_ch_setpoint_writable, v); }},
        {"cooling_supported", [](Fixture& f, const json::Value& v) { set_flag(f.link.boiler.cooling_supported, v); }},
        {"flame", [](Fixture& f, const json::Value& v) { set_flag(f.link.boiler.flame, v); }},
        {"ch_active", [](Fixture& f, const json::Value& v) { set_flag(f.link.boiler.ch_active, v); }},
        {"dhw_active", [](Fixture& f, const json::Value& v) { set_flag(f.link.boiler.dhw_active, v); }},
    };
    return kSetters;
}

const Setter& find_setter(const std::string& name) {
    for (const auto* setters : {&link_setters(), &control_setters(), &boiler_setters()}) {
        const auto found = setters->find(name);
        if (found != setters->end()) {
            return found->second;
        }
    }
    throw std::runtime_error("the fixture does not know the state " + name);
}

template <typename Value>
double to_number(Value value) {
    return static_cast<double>(value);
}

void add_link_states(States& states, const link::OpenThermLink& link) {
    const link::RemoteOverride& remote = link.room_target.remote();
    states["seen"] = to_number(link.presence.has_answered());
    states["repeat"] = to_number(link.repeat.first_failure_ms().has_value());
    if (link.repeat.first_failure_ms().has_value()) {
        states["first_failure"] = to_number(*link.repeat.first_failure_ms());
    }
    states["parity_errors"] = to_number(link.statistics.parity_errors);
    states["other_invalid"] = to_number(link.statistics.other_invalid);
    states["timeouts"] = to_number(link.statistics.timeouts);
    states["not_initialised"] = to_number(link.statistics.not_initialised);
    states["room_target"] = to_number(link.room_target.target_c());
    states["override"] = to_number(remote.active_c);
    states["override_last"] = to_number(remote.last_c);
    states["override_count"] = to_number(remote.count);
    states["override_cancelled"] = to_number(remote.cancelled_c);
    states["override_function"] = to_number(remote.function);
    states["dhw_setpoint"] = to_number(link.settings.dhw_setpoint_c);
    // With B145 a word counts a moment later, when it is answered.
    states["id14_sent"] = to_number(link.history.max_modulation_sent + (link.history.max_modulation_is_open ? 1 : 0));
    states["cooling_level_sent"] = to_number(link.history.cooling_level_sent);
    states["caps"] = capability_letters(link.capabilities);
}

void add_control_states(States& states, const ControlStandIn& control) {
    states["flow"] = to_number(control.inputs.flow_c);
    states["cooling_call"] = to_number(control.inputs.cooling_called);
    states["cooling_level"] = to_number(control.cooling_level_percent);
    states["cooling_changed"] = to_number(control.cooling_changed_ms);
    states["pid_max"] = to_number(control.pid_max_c);
    states["pid_integral"] = to_number(control.pid_integral);
}

void add_boiler_states(States& states, const link::BoilerModel& boiler) {
    states["last_status"] = boiler.last_status.has_value() ? to_number(*boiler.last_status) : -1.0;
    states["fault"] = to_number(boiler.fault);
    states["ch_active"] = to_number(boiler.ch_active);
    states["dhw_active"] = to_number(boiler.dhw_active);
    states["flame"] = to_number(boiler.flame);
    states["cooling_active"] = to_number(boiler.cooling_active);
    states["ch2_active"] = to_number(boiler.ch2_active);
    states["diagnostic"] = to_number(boiler.diagnostic);
    states["t_boiler"] = to_number(boiler.flow_c.value);
    states["t_return"] = to_number(boiler.return_c.value);
    states["t_dhw"] = to_number(boiler.dhw_c.value);
    states["t_dhw2"] = to_number(boiler.dhw2_c.value);
    states["t_outside"] = to_number(boiler.outside_c.value);
    states["pressure"] = to_number(boiler.pressure_bar.value);
    states["t_exhaust"] = to_number(boiler.exhaust_c);
    states["modulation"] = to_number(boiler.modulation_percent);
    states["burner_starts"] = to_number(boiler.burner_starts);
    states["burner_hours"] = to_number(boiler.burner_hours);
    states["fault_flags"] = to_number(boiler.fault_flags);
    states["oem_fault"] = to_number(boiler.oem_fault);
    states["max_tset"] = to_number(boiler.max_ch_setpoint_c);
    states["ch_upper"] = to_number(boiler.ch_upper_c);
    states["ch_lower"] = to_number(boiler.ch_lower_c);
    states["dhw_upper"] = to_number(boiler.dhw_upper_c);
    states["dhw_lower"] = to_number(boiler.dhw_lower_c);
    states["capacity"] = to_number(boiler.capacity_kw);
    states["min_modulation"] = to_number(boiler.min_modulation_percent);
    states["dhw_present"] = to_number(boiler.dhw_present);
    states["control_type"] = to_number(boiler.on_off_only);
    states["cooling_supported"] = to_number(boiler.cooling_supported);
    states["dhw_config"] = to_number(boiler.dhw_storage_tank);
    states["low_load"] = to_number(boiler.low_load);
    states["member_id"] = to_number(boiler.member_id);
    states["dhw_writable"] = to_number(boiler.dhw_setpoint_writable);
    states["max_writable"] = to_number(boiler.max_ch_setpoint_writable);
    states["ot_version"] = to_number(boiler.protocol_version);
    states["product_type"] = to_number(boiler.product_type);
}

void add_health_states(States& states, const link::HealthCounters& health) {
    states["tret_samples"] = to_number(health.return_samples);
    states["tret_zero"] = to_number(health.return_zero);
    states["tret_mirror"] = to_number(health.return_mirror);
    states["outside_samples"] = to_number(health.outside_samples);
    states["flame_rises"] = to_number(health.flame_rises);
    states["id14_ignored_count"] = to_number(health.modulation_ignored_count);
    states["id14_ignored"] = to_number(health.modulation_limit_ignored);
    states["hp_likely"] = to_number(health.heat_pump_likely);
}

bool is_same(const StateValue& a, const StateValue& b) {
    const double* const a_number = std::get_if<double>(&a);
    const double* const b_number = std::get_if<double>(&b);
    if (a_number != nullptr && b_number != nullptr && std::isnan(*a_number) && std::isnan(*b_number)) {
        return true;
    }
    return a == b;
}

std::string describe(const StateValue& value) {
    const double* const number = std::get_if<double>(&value);
    return number != nullptr ? std::to_string(*number) : std::get<std::string>(value);
}

}  // namespace

link::PassResult Fixture::pass(float own_setpoint_c, float room_c) {
    const link::PassInput input = {
        .own_setpoint_c = own_setpoint_c, .room_known = !std::isnan(room_c), .calibrating = control.calibrating};
    const link::ControlWork work = link::begin_pass(link, now_ms, input);
    control.run(work, now_ms, link, room_c);
    return link::exchange(link, now_ms, control.request());
}

void set_states(Fixture& fixture, const json::Value& states) {
    for (const auto& [name, value] : states.members()) {
        find_setter(name)(fixture, value);
    }
}

States snapshot(const Fixture& fixture) {
    States states;
    add_link_states(states, fixture.link);
    add_control_states(states, fixture.control);
    add_boiler_states(states, fixture.link.boiler);
    add_health_states(states, fixture.link.health.counters());
    return states;
}

std::vector<std::string> compare_changes(const States& before, const States& after, const json::Value& expected) {
    std::vector<std::string> differences;
    for (const auto& [name, value] : after) {
        const auto old = before.find(name);
        const bool has_changed = old == before.end() || !is_same(old->second, value);
        if (has_changed && !expected.has(name)) {
            differences.push_back(name + " changed to " + describe(value));
        }
    }
    for (const auto& [name, value] : expected.members()) {
        const StateValue wanted =
            value.type() == json::Value::Type::String ? StateValue(value.text()) : StateValue(number_or_nan(value));
        const auto now = after.find(name);
        if (now == after.end() || !is_same(now->second, wanted)) {
            differences.push_back(name + " is " + (now == after.end() ? "not there" : describe(now->second)) +
                                  ", expected " + describe(wanted));
        }
    }
    return differences;
}

std::string capability_letters(const link::CapabilityMap& map) {
    std::string letters;
    for (const std::uint8_t id : link::CapabilityMap::kIds) {
        letters += "PSUQ"[static_cast<std::size_t>(map.state(id))];
    }
    return letters;
}

void set_capability_letters(link::CapabilityMap& map, std::string_view letters) {
    link::CapabilityRecord record;
    for (std::size_t i = 0; i < letters.size(); ++i) {
        record.unsupported |= letters[i] == 'U' ? 1U << i : 0U;
        record.quarantined |= letters[i] == 'Q' ? 1U << i : 0U;
    }
    (void)map.load(record, 0);
    for (std::size_t i = 0; i < letters.size(); ++i) {
        if (letters[i] == 'S') {
            map.learn({.type = link::MessageType::ReadAck, .data_id = std::span(link::CapabilityMap::kIds)[i]});
        }
    }
}

}  // namespace ot3::test
