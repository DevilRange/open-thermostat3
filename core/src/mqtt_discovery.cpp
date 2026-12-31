#include "ot3/mqtt_discovery.h"

#include <algorithm>
#include <array>

#include "ot3/mqtt_announcement.h"
#include "ot3/mqtt_availability.h"
#include "ot3/mqtt_burner.h"
#include "ot3/mqtt_entities.h"
#include "ot3/mqtt_hold.h"
#include "ot3/mqtt_sensor_message.h"
#include "ot3/mqtt_state.h"
#include "ot3/room_limits.h"

namespace ot3::mqtt {

namespace {

using settings::Id;

constexpr std::array<std::string_view, kWithdrawals> kOldClimateNames = {"dhw", "manual", "climate"};

struct Climate {
    std::string_view object;
    std::string_view name;
    std::string_view id_prefix;
    std::string_view mode;      ///< key in the state message and name of the command
    std::string_view setpoint;  ///< the same
    std::string_view current;
    std::string_view action;
};

constexpr std::array kClimates = {
    Climate{
        .object = "ch_auto",
        .name = "Central Heating",
        .id_prefix = "diyless_heat_",
        .mode = "mode",
        .setpoint = "targetTemperature",
        .current = "temperature",
        .action = "action",
    },
    Climate{
        .object = "dhw",
        .name = "Domestic Hot Water",
        .id_prefix = "diyless_dhw_",
        .mode = "DHWMode",
        .setpoint = "DHWSetpoint",
        .current = "DHWTemperature",
        .action = "DHWAction",
    },
    Climate{
        .object = "ch_manual",
        .name = "Heating Manual Mode",
        .id_prefix = "diyless_manual_",
        .mode = "mode_manual",
        .setpoint = "targetTemperature_manual",
        .current = "temperature_manual",
        .action = "action_manual",
    },
};

/// The members of a climate message that belong to one value.
struct ClimateValue {
    std::string_view command;  ///< name of the member with the command topic; empty = it cannot be set
    std::string_view topic;
    std::string_view value_template;
    std::string_view Climate::* key = nullptr;
};

constexpr std::array kClimateValues = {
    ClimateValue{.command = "", .topic = "act_t", .value_template = "act_tpl", .key = &Climate::action},
    ClimateValue{
        .command = "mode_cmd_t",
        .topic = "mode_stat_t",
        .value_template = "mode_stat_tpl",
        .key = &Climate::mode,
    },
    ClimateValue{
        .command = "temp_cmd_t",
        .topic = "temp_stat_t",
        .value_template = "temp_stat_tpl",
        .key = &Climate::setpoint,
    },
    ClimateValue{.command = "", .topic = "curr_temp_t", .value_template = "curr_temp_tpl", .key = &Climate::current},
};

constexpr std::array kSwitchTexts = {
    FixedText{.name = "command_template", .value = R"({"skd_en": {{ value | lower }} })"},
    FixedText{.name = "icon", .value = "mdi:calendar-clock"},
};

struct FixedFlag {
    std::string_view name;
    bool value = false;
};

constexpr std::array kSwitchFlags = {
    FixedFlag{.name = "payload_on", .value = true},
    FixedFlag{.name = "payload_off", .value = false},
    FixedFlag{.name = "state_on", .value = true},
    FixedFlag{.name = "state_off", .value = false},
};

struct Button {
    std::string_view object;
    std::string_view name;
    Group group = Group::Climate;
};

constexpr std::array kButtons = {
    Button{.object = "btnDisplayOn", .name = "Turn screen ON", .group = Group::Climate},
    Button{.object = "btnDisplayDimOn", .name = "Dim screen", .group = Group::ScreenDim},
    Button{.object = "btnDisplayOff", .name = "Turn screen OFF", .group = Group::ScreenOff},
};

constexpr std::span kOldClimates(kOldClimateNames);
constexpr std::span kClimateRows(kClimates);
constexpr std::span kEntityRows(kEntities);
constexpr std::span kButtonRows(kButtons);

// The order of the announcements: climates, the switch, sensors, buttons, and then ours.
constexpr std::size_t kSwitch = kClimates.size();
constexpr std::size_t kFirstEntity = kSwitch + 1;
constexpr std::size_t kFirstButton = kFirstEntity + kEntities.size();
static_assert(kFirstButton + kButtons.size() == kAnnouncements);
constexpr std::size_t kBoostSwitch = kAnnouncements;
constexpr std::size_t kFallbackSensor = kBoostSwitch + 1;
constexpr std::size_t kOutsideFallbackSensor = kFallbackSensor + 1;
constexpr std::size_t kOldBuiltinSensor = kOutsideFallbackSensor + 1;  // is only removed
constexpr std::size_t kBurnerPhaseSensor = kOldBuiltinSensor + 1;
constexpr std::size_t kBurnerEndSensor = kBurnerPhaseSensor + 1;
static_assert(kBurnerEndSensor + 1 == kAnnouncements + kOwnAnnouncements);
static_assert(kBurnerEndSensor + 1 - kBurnerPhaseSensor == kBurnerAnnouncements);

constexpr std::string_view kTopicEnd = "/config";

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

[[gnu::noinline]] bool is_cooling(const settings::Settings& settings) {
    return settings.get<Id::ChMode>() == "cool";
}

/// The parts of a topic that differ.
struct Place {
    std::string_view component;
    std::string_view object;
    std::string_view separator = "/";  ///< between the ID and the object
};

/// Three of the four have the availability of the service; the fourth tells whether it is chosen.
bool is_vendor_weather(std::size_t index) {
    return index >= kFirstEntity && index < kFirstButton &&
           kEntityRows[index - kFirstEntity].object.starts_with("dlOutSen");
}

[[gnu::noinline]] Place place_of(std::size_t index) {
    if (index < kSwitch) {
        return {.component = "climate", .object = kClimateRows[index].object};
    }
    if (index == kSwitch) {
        return {.component = "switch", .object = "schedule"};
    }
    if (index < kFirstButton) {
        const Entity& entity = kEntityRows[index - kFirstEntity];
        return {.component = entity.quantity.binary ? "binary_sensor" : "sensor", .object = entity.object};
    }
    if (index == kBoostSwitch) {
        return {.component = "switch", .object = "boost"};
    }
    if (index == kFallbackSensor) {
        return {.component = "binary_sensor", .object = kFallbackEntity.object};
    }
    if (index == kOutsideFallbackSensor) {
        return {.component = "binary_sensor", .object = kOutsideFallbackEntity.object};
    }
    if (index == kOldBuiltinSensor) {
        return {.component = "sensor", .object = kOldBuiltinObject};
    }
    if (index >= kBurnerPhaseSensor) {
        return {.component = "sensor", .object = index == kBurnerPhaseSensor ? kBurnerPhaseObject : kBurnerEndObject};
    }
    return {.component = "button", .object = kButtonRows[index - kFirstButton].object, .separator = "_"};
}

/// The part of a climate entity that is not only texts.
struct ClimateRange {
    SetpointRange setpoint;
    float step_k = 1.0F;
    bool cooling = false;
};

ClimateRange range_of(std::size_t climate, const AnnouncedFacts& facts) {
    switch (climate) {
        case 0:
            return {.setpoint = facts.room, .step_k = facts.room_step_k, .cooling = facts.cooling};
        case 1:
            return {.setpoint = hot_water_range()};
        default:
            return {.setpoint = facts.manual};
    }
}

[[gnu::noinline]] void write_climate_range(Announcement& out, const ClimateRange& range) {
    out.member("min_temp").number(range.setpoint.lowest_c);
    out.member("max_temp").number(range.setpoint.highest_c);
    out.member("temp_step").number(range.step_k);
    JsonWriter& modes = out.member("modes");
    modes.open('[');
    modes.text("heat");
    if (range.cooling) {
        modes.text("cool");
    }
    modes.text("off");
    modes.close(']');
}

[[gnu::noinline]] void write_climate(Announcement& out, const Climate& climate, const ClimateRange& range) {
    out.text("name", climate.name);
    out.short_availability();
    for (const ClimateValue& value : kClimateValues) {
        if (!value.command.empty()) {
            out.command(value.command, climate.*value.key);
        }
        out.state(value.topic, value.value_template, climate.*value.key);
    }
    out.flag("pl_on", true);
    out.flag("pl_off", false);
    write_climate_range(out, range);
    out.ids(climate.id_prefix, "", "");
}

[[gnu::noinline]] void write_switch_flags(Announcement& out) {
    for (const FixedFlag& fixed : kSwitchFlags) {
        out.flag(fixed.name, fixed.value);
    }
}

[[gnu::noinline]] void write_switch(Announcement& out) {
    out.text("name", "Schedule Switch");
    out.short_availability();
    out.state("state_topic", "value_template", "scheduleEnabled");
    write_switch_flags(out);
    out.command("command_topic", "schedule");
    out.texts(kSwitchTexts);
    out.ids("diyless_schedulesw_", "", "");
}

[[gnu::noinline]] void write_button(Announcement& out, const Button& button, const Topics& topics) {
    out.availability(button.group);
    out.text("name", button.name);
    out.topic("command_topic", topics.command(button.object));
    out.ids(kDevicePrefix, "_", button.object);
}

}  // namespace

Topic withdrawal_topic(std::size_t index) {
    Topic topic("homeassistant/climate/diyless_thermostat_");
    topic.add(kOldClimates[index]).add(kTopicEnd);
    return topic;
}

AnnouncedFacts facts_to_announce(const settings::Settings& settings, const LiveValues& live,
                                 const MqttDeviations& fixes) {
    constexpr std::uint32_t kShortestExpiryS = 60;
    const std::uint32_t two_periods_s = std::uint32_t{2} * settings.get<Id::HaStatePeriod>();
    const settings::RoomLimits room = settings::room_limits(settings);
    return {
        .room = fixes.setpoints_limited ? SetpointRange{.lowest_c = room.lowest_c, .highest_c = room.highest_c}
                                        : room_range(settings),
        .room_step_k = settings.get<Id::RoomSpStep>(),
        .manual = manual_range(settings, live.boiler, fixes.limits_announced),
        .expire_after_s = std::max(kShortestExpiryS, two_periods_s),
        .cooling = live.boiler.cooling_supported || (fixes.current_mode_announced && is_cooling(settings)),
        .topics_have_id = settings.get<Id::MqttIdTopics>(),
        .outside_has_own_group = fixes.outside_has_own_group,
        .texts_are_text = fixes.fault_flags_are_text,
        .boost = fixes.boost_from_mqtt,
        .room_fallback = settings.get<Id::SensorFallback>(),
        .outside_fallback = tells_outside_fallback(settings, fixes),
        .link_state_told = fixes.link_state_told,
        .vendor_weather_removed = fixes.vendor_weather_removed,
        .burner_protection = tells_burner_protection(settings) && live.burner_was_announced,
        .burner_was_announced = live.burner_was_announced,
    };
}

Topic Announcer::topic(std::size_t index) const {
    const Place place = place_of(index);
    Topic topic("homeassistant/");
    topic.add(place.component).add("/").add(kDevicePrefix).add(topics_.id().text());
    topic.add(place.separator).add(place.object).add(kTopicEnd);
    return topic;
}

bool Announcer::is_offered(std::size_t index) const {
    switch (index) {
        case kBoostSwitch:
            return facts_.boost;
        case kFallbackSensor:
            return facts_.room_fallback;
        case kOutsideFallbackSensor:
            return facts_.outside_fallback;
        case kOldBuiltinSensor:
            return false;
        case kBurnerPhaseSensor:
        case kBurnerEndSensor:
            return facts_.burner_protection;
        default:
            return !(facts_.vendor_weather_removed && is_vendor_weather(index));
    }
}

bool Announcer::may_be_left(std::size_t index) const {
    if (index == kOldBuiltinSensor) {
        return facts_.builtin_with_any_source;
    }
    return index >= kBurnerPhaseSensor && facts_.burner_was_announced;
}

std::optional<std::string_view> Announcer::message(std::size_t index, std::span<char> buffer) const {
    if (!is_offered(index)) {
        return std::string_view();
    }
    Announcement out(topics_, *origin_, buffer);
    if (index < kSwitch) {
        write_climate(out, kClimateRows[index], range_of(index, facts_));
        if (index == 0 && facts_.boost) {
            write_presets(out);
        }
    } else if (index == kSwitch) {
        write_switch(out);
    } else if (index < kFirstButton) {
        write_entity(out, kEntityRows[index - kFirstEntity], topics_, facts_);
    } else if (index < kAnnouncements) {
        write_button(out, kButtonRows[index - kFirstButton], topics_);
    } else if (index == kBoostSwitch) {
        write_boost_switch(out);
    } else if (index == kFallbackSensor) {
        write_entity(out, kFallbackEntity, topics_, facts_);
    } else if (index == kOutsideFallbackSensor) {
        write_outside_fallback(out, topics_, facts_);
    } else if (index == kBurnerPhaseSensor) {
        write_burner_phase(out, topics_, facts_.expire_after_s);
    } else {
        write_burner_end(out, topics_, facts_.expire_after_s);
    }
    return out.finish();
}

}  // namespace ot3::mqtt
