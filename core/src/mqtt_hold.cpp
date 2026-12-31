#include "ot3/mqtt_hold.h"

#include <algorithm>
#include <array>

namespace ot3::mqtt {

namespace {

using schedule::HoldMode;
using schedule::HoldRequest;

/// Home Assistant's word for no preset. It belongs in no list of presets, but it is sent as a command and as a state.
constexpr std::string_view kNoPreset = "none";

constexpr std::array kPresets = {HoldMode::Boost, HoldMode::Away, HoldMode::Vacation};

/// As the page sends it for its button. The usual one of the hold itself, the setting `frostTemp` (spec 03b, 4.5), is
/// lower by default.
constexpr float kVacationC = 10.0F;

constexpr std::string_view kOn = "on";
constexpr std::string_view kOff = "off";

constexpr std::array kSwitchTexts = {
    FixedText{.name = "name", .value = "Boost"},
    FixedText{.name = "payload_on", .value = kOn},
    FixedText{.name = "payload_off", .value = kOff},
    FixedText{.name = "value_template", .value = "{{'on' if value_json.holdMode == 'boost' else 'off'}}"},
    FixedText{.name = "icon", .value = "mdi:rocket-launch"},
};

constexpr std::array kPresetTexts = {
    FixedText{
        .name = "preset_mode_value_template",
        .value = "{{'none' if value_json.holdMode == 'off' else value_json.holdMode}}",
    },
    FixedText{
        .name = "json_attributes_template",
        .value = "{{ {'hold_temperature': value_json.holdSetpoint, "
                 "'hold_end': value_json.holdUntil | timestamp_local(none)} | tojson }}",
    },
};

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

[[gnu::noinline]] std::optional<HoldMode> read_switch(std::string_view payload) {
    if (payload == kOn) {
        return HoldMode::Boost;
    }
    return payload == kOff ? std::optional(HoldMode::Off) : std::nullopt;
}

[[gnu::noinline]] std::optional<HoldMode> read_preset(std::string_view payload) {
    if (payload == kNoPreset) {
        return HoldMode::Off;
    }
    const auto* const mode = std::ranges::find(kPresets, payload, schedule::text_of);
    return mode == kPresets.end() ? std::nullopt : std::optional(*mode);
}

/// Without a temperature and a time: the usual ones.
[[gnu::noinline]] WantedHold usual_hold(const std::optional<HoldMode>& mode) {
    WantedHold wanted;
    if (mode.has_value()) {
        wanted.request.emplace().mode = *mode;
    }
    return wanted;
}

[[gnu::noinline]] WantedHold read_values(std::string_view payload, const schedule::ScheduleDeviations& fixes) {
    const schedule::SentHold sent = schedule::read_hold_request(payload, fixes);
    WantedHold wanted{.refusal = sent.refusal, .request = std::nullopt};
    if (sent.refusal == settings::Refusal::None) {
        wanted.request = sent.request;
    }
    return wanted;
}

[[gnu::noinline]] WantedHold read_wanted(Incoming command, std::string_view payload,
                                         const schedule::ScheduleDeviations& fixes) {
    if (command == Incoming::Hold) {
        return read_values(payload, fixes);
    }
    return usual_hold(command == Incoming::Boost ? read_switch(payload) : read_preset(payload));
}

[[gnu::noinline]] bool is_running(const HoldRequest& wanted, HoldMode running) {
    return wanted.mode == running && !wanted.temperature_c.has_value() && wanted.minutes == 0;
}

}  // namespace

WantedHold read_hold_command(Incoming command, std::string_view payload, HoldMode running, float frost_protection_c,
                             const schedule::ScheduleDeviations& fixes) {
    WantedHold wanted = read_wanted(command, payload, fixes);
    if (!wanted.request.has_value()) {
        return wanted;
    }
    if (wanted.request->mode == HoldMode::Off) {
        wanted.ends_only_a_boost = command == Incoming::Boost;
    } else if (is_running(*wanted.request, running)) {
        wanted.request.reset();
    } else if (command == Incoming::Preset && wanted.request->mode == HoldMode::Vacation) {
        wanted.request->temperature_c = kVacationC;
    } else if (wanted.request->mode == HoldMode::Vacation && !wanted.request->temperature_c.has_value()) {
        wanted.request->temperature_c = std::max(kVacationC, frost_protection_c);
    }
    return wanted;
}

void write_hold(JsonWriter& json, const HoldReport& hold) {
    const bool is_held = hold.mode != HoldMode::Off;
    json.name("holdMode").text(schedule::text_of(hold.mode));
    json.name("holdSetpoint").number(is_held ? hold.temperature_c : kNoTemperature);
    json.name("holdUntil");
    if (is_held && hold.until_s != 0) {
        json.whole(hold.until_s);
    } else {
        json.null();
    }
}

void write_presets(Announcement& out) {
    JsonWriter& presets = out.member("preset_modes");
    presets.open('[');
    for (const HoldMode mode : kPresets) {
        presets.text(schedule::text_of(mode));
    }
    presets.close(']');
    out.command("preset_mode_command_topic", "preset");
    out.state_topic("preset_mode_state_topic");
    out.state_topic("json_attributes_topic");
    out.texts(kPresetTexts);
}

void write_boost_switch(Announcement& out) {
    out.texts(kSwitchTexts);
    out.short_availability();
    out.command("command_topic", "boost");
    out.state_topic("state_topic");
    out.ids("diyless_boost_", "", "");
}

}  // namespace ot3::mqtt
