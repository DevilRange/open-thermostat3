#include "live_message.h"

#include "cut.h"
#include "error_text.h"
#include "ot3/heating_action.h"
#include "ot3/mqtt_ranges.h"
#include "ot3/number_text.h"
#include "ot3/ot_boiler.h"
#include "ot3/room_limits.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_requests.h"
#include "short_text.h"

namespace ot3::network {

namespace {

using settings::Id;
using settings::Settings;

bool is_manual(const Settings& settings) {
    return settings.get<Id::ChMode>() == "manual";
}

/// A limit that the boiler has not told does not narrow the dial, as in the original.
constexpr bool kUnknownIsOpen = true;

/// The range of the dial on the page.
mqtt::SetpointRange heating_range(const Settings& settings, const Readings& readings) {
    if (is_manual(settings)) {
        return mqtt::manual_range(settings, readings.boiler.model, kUnknownIsOpen);
    }
    const settings::RoomLimits room = settings::room_limits(settings);
    return {.lowest_c = room.lowest_c, .highest_c = room.highest_c};
}

/// The range of the dial for hot water: as much of 30 to 80 as the boiler takes (B146). Home Assistant keeps 30 to 80.
mqtt::SetpointRange hot_water_range(const Readings& readings) {
    const link::DhwRange range = link::dhw_setpoint_choice(readings.boiler.model);
    return {.lowest_c = static_cast<float>(range.lower_c), .highest_c = static_cast<float>(range.upper_c)};
}

/// The target that was sent, within the range if there is one.
std::optional<float> read_target(std::string_view text, const mqtt::SetpointRange* range) {
    const std::optional<float> target = control::parse_number(text);
    return target.has_value() && range != nullptr ? mqtt::limited(*target, *range) : target;
}

void set_target(Settings& settings, Id id, std::optional<float> target, const WebDeviations& fixes) {
    if (target.has_value() && settings::is_usable(id, *target, fixes.settings)) {
        static_cast<void>(settings.set(id, *target));
    }
}

LinkNow link_now(const BoilerReadings& boiler) {
    return {.boiler_lost = boiler.is_lost, .cooling_requested = boiler.cooling_requested};
}

[[gnu::noinline]] void write_number_text(JsonPrinter& json, std::string_view name, float value, Decimals decimals) {
    json.text(name, number_text(value, decimals).view());
}

[[gnu::noinline]] void write_heating(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    const bool manual = is_manual(settings);
    const float current_c =
        manual ? link::told_number(readings.boiler.model.flow_c) : readings.room_sensor.temperature_c;
    const float target_c = manual ? settings.get<Id::ManualSetpoint>() : settings.get<Id::RoomSp>();
    const mqtt::SetpointRange range = heating_range(settings, readings);
    write_number_text(json, "c_current", current_c, Decimals::One);
    write_number_text(json, "c_target", target_c, Decimals::One);
    json.text("c_mode", settings.get<Id::ChMode>());
    json.text("c_action", heating_action(settings.get<Id::ChMode>(), readings.boiler.model, link_now(readings.boiler)));
    json.text("c_error", error_text(readings).text());
    write_number_text(json, "c_step", settings.get<Id::RoomSpStep>(), Decimals::Two);
    json.flag("c_cool_avail", readings.boiler.model.cooling_supported);
    json.number("c_min", range.lowest_c);
    json.number("c_max", range.highest_c);
}

[[gnu::noinline]] void write_hot_water(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    const mqtt::SetpointRange range = hot_water_range(readings);
    write_number_text(json, "w_current", link::told_number(readings.boiler.model.dhw_c), Decimals::One);
    write_number_text(json, "w_target", settings.get<Id::DhwSp>(), Decimals::One);
    json.text("w_mode", settings.get<Id::DhwMode>());
    json.text("w_action",
              hot_water_action(settings.get<Id::DhwMode>(), readings.boiler.model, link_now(readings.boiler)));
    json.number("w_min", range.lowest_c);
    json.number("w_max", range.highest_c);
}

}  // namespace

std::optional<float> take_live_message(Settings& settings, const Readings& readings, const WebDeviations& fixes,
                                       std::string_view message) {
    const std::size_t separator = message.find('=');
    if (separator == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view name = front_of(message, separator);
    const std::string_view value = rest_after(message, separator + 1);
    if (name == "c_mode") {
        settings::set_heating_mode(settings, value);
    } else if (name == "w_mode") {
        settings::set_hot_water_mode(settings, value);
    } else if (name == "c_target") {
        const mqtt::SetpointRange range = heating_range(settings, readings);
        const std::optional<float> target = read_target(value, fixes.targets_limited ? &range : nullptr);
        if (!is_manual(settings)) {
            return target;
        }
        set_target(settings, Id::ManualSetpoint, target, fixes);
    } else if (name == "w_target") {
        const mqtt::SetpointRange range = hot_water_range(readings);
        set_target(settings, Id::DhwSp, read_target(value, fixes.targets_limited ? &range : nullptr), fixes);
    }
    return std::nullopt;
}

void write_live_state(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    write_heating(json, settings, readings);
    write_hot_water(json, settings, readings);
    json.text("holdMode", schedule::text_of(readings.hold.mode));
    if (readings.hold.mode != schedule::HoldMode::Off) {
        json.number("holdSetpoint", readings.hold.temperature_c);
        json.whole("holdUntil", readings.hold.until_s);
        if (readings.hold.until_s == 0 && readings.hold.left_s.has_value()) {
            json.whole("holdLeft", *readings.hold.left_s);  // ours: otherwise the page says "until cancelled"
        }
    }
}

}  // namespace ot3::network
