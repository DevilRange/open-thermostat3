#include "ot3/mqtt_commands.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <span>

#include "ot3/json_reader.h"
#include "ot3/json_writer.h"
#include "ot3/mqtt_hold.h"
#include "ot3/mqtt_ranges.h"
#include "ot3/number_text.h"
#include "ot3/room_limits.h"
#include "ot3/room_source_names.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_requests.h"

namespace ot3::mqtt {

namespace {

using schedule::HoldMode;
using schedule::ScheduleDeviations;
using settings::Id;
using settings::Refusal;
using settings::Settings;
using settings::SettingsDeviations;

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

constexpr float kTenths = 10.0F;
constexpr float kHundredths = 100.0F;
constexpr std::int32_t kBluetooth = 2;

/// A command that stores a temperature.
struct Setpoint {
    Incoming command;
    Id id;
};
constexpr std::array kSetpoints = {
    Setpoint{Incoming::ManualSetpoint, Id::ManualSetpoint},
    Setpoint{Incoming::HotWaterSetpoint, Id::DhwSp},
    Setpoint{Incoming::ChMax, Id::ChLimit},
};

/// What the commands need to know besides their text.
struct Circumstances {
    const link::BoilerModel* boiler;
    const MqttDeviations* fixes;
};

/// The setpoint as it may be stored (B60). CH max is no setpoint but a limit, and has no announced range.
[[gnu::noinline]] float allowed(const Settings& settings, Incoming command, float value_c, const Circumstances& now) {
    if (!now.fixes->setpoints_limited) {
        return value_c;
    }
    switch (command) {
        case Incoming::RoomSetpoint:
            return settings::kept_within_room_limits(settings, value_c);
        case Incoming::ManualSetpoint:
            // Whatever is announced: a limit that nobody knows must not turn every setpoint into 10.
            return limited(value_c, manual_range(settings, *now.boiler, true));
        case Incoming::HotWaterSetpoint:
            return limited(value_c, hot_water_range());
        default:
            return value_c;
    }
}

/// The original reads numbers up to the first zero byte, but compares words as a whole.
std::string_view up_to_zero_byte(std::string_view payload) {
    return payload.substr(0, payload.find('\0'));
}

[[gnu::noinline]] std::optional<float> number_in(std::string_view payload) {
    return control::parse_number(up_to_zero_byte(payload));
}

/// The number in the text, rounded and as far as it is allowed. Nothing if there is none, or if it is too large to be
/// rounded.
[[gnu::noinline]] std::optional<float> setpoint_in(std::string_view payload, const Settings& settings, Incoming command,
                                                   const Circumstances& now) {
    const float parts = command == Incoming::RoomSetpoint ? kHundredths : kTenths;
    const std::optional<float> number = number_in(payload);
    if (!number.has_value() || !std::isfinite(*number * parts)) {
        return std::nullopt;
    }
    return allowed(settings, command, std::round(*number * parts) / parts, now);
}

/// False if the number was ignored.
[[gnu::noinline]] bool take_setpoint(Settings& settings, const Setpoint& setpoint, std::string_view payload,
                                     const Circumstances& now) {
    const std::optional<float> value_c = setpoint_in(payload, settings, setpoint.command, now);
    return value_c.has_value() && settings.set(setpoint.id, *value_c);
}

/// Rounded to tenths, then without its fraction, then cut to 8 bits, as in the original: 17.7 gives 17, 256 gives 0 and
/// -1 gives 255. With B56 numbers outside 0 to 100 are ignored. False if the number was ignored.
[[gnu::noinline]] bool take_max_modulation(Settings& settings, std::string_view payload, const MqttDeviations& fixes) {
    using Whole = std::numeric_limits<std::int32_t>;
    constexpr std::uint32_t kEightBits = 0xFF;
    constexpr float kHighestPercent = 100.0F;
    const std::optional<float> number = number_in(payload);
    if (!number.has_value()) {
        return false;
    }
    if (fixes.modulation_range_checked && (*number < 0.0F || *number > kHighestPercent)) {
        return false;
    }
    const double tenths = std::round(static_cast<double>(*number) * static_cast<double>(kTenths));
    const double whole = std::clamp(tenths / static_cast<double>(kTenths), static_cast<double>(Whole::min()),
                                    static_cast<double>(Whole::max()));
    const auto bits = static_cast<std::uint32_t>(static_cast<std::int32_t>(whole));
    settings.set<Id::ModLevel>(static_cast<std::int32_t>(bits & kEightBits));
    return true;
}

/// Chooses Bluetooth. The original forgets the address of the sensor, so that there is no value until the user finds
/// the sensor again on the web page. With B49 it stays, and without one there is nothing to choose, as on the web page.
/// The page of the original can leave the text `null` behind, which is no address either.
[[gnu::noinline]] void choose_bluetooth(Settings& settings, const MqttDeviations& fixes) {
    if (!fixes.bluetooth_address_kept) {
        settings.take_text(Id::BleSensorAddr, 0);
    } else if (!settings::is_sensor_address(settings.get<Id::BleSensorAddr>())) {
        return;
    }
    settings.set<Id::TempSource>(kBluetooth);
}

[[gnu::noinline]] std::optional<std::int32_t> source_named(std::string_view payload) {
    using settings::kRoomSourceNames;
    const auto* const name = std::ranges::find(kRoomSourceNames, payload);
    return name == kRoomSourceNames.end() ? std::nullopt
                                          : std::optional(static_cast<std::int32_t>(name - kRoomSourceNames.begin()));
}

/// Also with a plus sign or zeros before it. As in the original the external sensor has only a name.
[[gnu::noinline]] std::optional<std::int32_t> source_numbered(std::string_view payload) {
    const std::string_view digits = up_to_zero_byte(payload).substr(payload.starts_with('+') ? 1 : 0);
    unsigned number = 0;
    const auto [end, error] = std::from_chars(digits.begin(), digits.end(), number);
    const bool is_source = error == std::errc() && end == digits.end() && number <= kBluetooth;
    return is_source ? std::optional(static_cast<std::int32_t>(number)) : std::nullopt;
}

[[gnu::noinline]] void take_room_source(Settings& settings, std::string_view payload, const MqttDeviations& fixes) {
    const std::optional<std::int32_t> name = source_named(payload);
    const std::optional<std::int32_t> source = name.has_value() ? name : source_numbered(payload);
    if (source == kBluetooth) {
        choose_bluetooth(settings, fixes);
    } else if (source.has_value()) {
        settings.set<Id::TempSource>(*source);
    }
}

/// The original has one name for hot water in its state message and another one in its setting, and takes both.
[[gnu::noinline]] void take_hot_water_mode(Settings& settings, std::string_view payload) {
    settings::set_hot_water_mode(settings, payload == "heat" ? "water" : payload);
}

[[gnu::noinline]] void take_manual_mode(Settings& settings, std::string_view payload) {
    if (payload == "heat") {
        settings::set_heating_mode(settings, "manual");
    } else if (payload == "off") {
        settings::set_heating_mode(settings, payload);
    }
}

[[gnu::noinline]] Refusal reason_against_schedule(std::string_view text, const SettingsDeviations& fixes) {
    if (fixes.schedule_checked && !settings::is_schedule(text)) {
        return Refusal::NoSchedule;
    }
    return settings::is_usable(Id::Schedule, text, fixes) ? Refusal::None : Refusal::ScheduleTooLong;
}

/// The rules of `/save-schedule`: a text is stored as it reads, every other value as JSON text.
[[gnu::noinline]] Refusal take_schedule_object(Settings& settings, const JsonValue& schedule,
                                               const SettingsDeviations& fixes) {
    const std::span<char> buffer = settings.text_buffer();
    const JsonReading reading = settings::reading_with(JsonReading::SlipsAllowed, fixes);
    const std::optional<std::size_t> length = schedule.type == JsonValue::Type::Text
                                                  ? decode_text(schedule, buffer)
                                                  : write_compact(schedule, buffer, reading);
    if (!length.has_value()) {
        return Refusal::NoRoom;
    }
    const Refusal refusal = reason_against_schedule({buffer.data(), *length}, fixes);
    if (refusal == Refusal::None) {
        settings.take_text(Id::Schedule, *length);
    }
    return refusal;
}

/// `{"skd_en":bool,"skd":{...}}`, both optional. Unlike the web request the original ignores a message that is broken.
[[gnu::noinline]] Refusal take_schedule(Settings& settings, std::string_view payload, const SettingsDeviations& fixes) {
    const JsonBody body{payload, settings::reading_with(JsonReading::SlipsAllowed, fixes)};
    if (json_break(body).has_value()) {
        return Refusal::BrokenJson;
    }
    const JsonValue schedule = find_member(body, "skd");
    if (schedule.type != JsonValue::Type::Null) {
        const Refusal refusal = take_schedule_object(settings, schedule, fixes);
        if (refusal != Refusal::None) {
            return refusal;
        }
    }
    settings::take_value(settings, Id::ScheduleEn, find_member(body, "skd_en"));
    return Refusal::None;
}

[[gnu::noinline]] Order take_config(Settings& settings, std::string_view payload, const SettingsDeviations& fixes) {
    Order order;
    order.config = settings::save_config(settings, payload, fixes);
    order.refusal = order.config.refusal;
    if (order.refusal != Refusal::None) {
        return order;
    }
    order.kind = Order::Kind::Config;
    const JsonBody body{payload, settings::reading_with(JsonReading::MissingValuesAllowed, fixes)};
    order.log_stream = flag_of(find_member(body, "otLogStream"));
    return order;
}

/// An order with this temperature, if there is one.
[[gnu::noinline]] Order temperature_order(Order::Kind kind, std::optional<float> value_c) {
    Order order;
    if (value_c.has_value()) {
        order.kind = kind;
        order.temperature_c = *value_c;
    }
    order.number_ignored = !value_c.has_value();
    return order;
}

/// F09. What is wanted, unless it is running already. An end is always passed on.
[[gnu::noinline]] Order take_hold(const Settings& settings, Incoming command, std::string_view payload,
                                  HoldMode running, const ScheduleDeviations& fixes) {
    Order order;
    const WantedHold wanted = read_hold_command(command, payload, running, settings.get<Id::FrostTemp>(), fixes);
    order.refusal = wanted.refusal;
    if (wanted.request.has_value()) {
        order.kind = wanted.ends_only_a_boost ? Order::Kind::EndBoost : Order::Kind::Hold;
        order.hold = *wanted.request;
    }
    return order;
}

/// Commands that only change a setting. False if a number was ignored.
[[gnu::noinline]] bool take_setting(Settings& settings, Incoming command, std::string_view payload,
                                    const Circumstances& now) {
    switch (command) {
        case Incoming::HeatingMode:
            settings::set_heating_mode(settings, payload);
            return true;
        case Incoming::ManualMode:
            take_manual_mode(settings, payload);
            return true;
        case Incoming::HotWaterMode:
            take_hot_water_mode(settings, payload);
            return true;
        case Incoming::MaxModulation:
            return take_max_modulation(settings, payload, *now.fixes);
        case Incoming::RoomSource:
            take_room_source(settings, payload, *now.fixes);
            return true;
        default:
            break;
    }
    const auto* const setpoint = std::ranges::find(kSetpoints, command, &Setpoint::command);
    return setpoint == kSetpoints.end() || take_setpoint(settings, *setpoint, payload, now);
}

Listening listening_of(const Settings& settings, const Recipient& recipient, const MqttDeviations& fixes) {
    const bool with_id = settings.get<Id::MqttIdTopics>();
    if (fixes.all_topics_follow) {
        return {.with_id = with_id, .outside_with_id = with_id, .schedule_with_id = with_id};
    }
    return {
        .with_id = with_id,
        .outside_with_id = recipient.had_id_at_start,
        .schedule_with_id = recipient.schedule_had_id,
    };
}

/// The integral comes back this way on purpose, with its time (4.4). What an old temperature is good for is decided by
/// control::PushedTemperature. The commands of F09 are not in the original, so they have no switch for this.
bool is_ignored_if_kept(Incoming command, const MqttDeviations& fixes) {
    switch (command) {
        case Incoming::Integral:
        case Incoming::RoomTemperature:
        case Incoming::OutsideTemperature:
            return false;
        case Incoming::Boost:
        case Incoming::Preset:
        case Incoming::Hold:
            return fixes.boost_from_mqtt;
        default:
            return fixes.kept_commands_ignored;
    }
}

/// Nothing if the message is not for us or too long.
[[gnu::noinline]] std::optional<Incoming> command_of(const Received& message, const Recipient& recipient,
                                                     const Settings& settings, const MqttDeviations& fixes) {
    if (message.payload.size() > kLongestIncoming) {
        return std::nullopt;
    }
    return read_topic(message.topic, recipient.id, listening_of(settings, recipient, fixes));
}

}  // namespace

Order take_message(Settings& settings, const Recipient& recipient, const Received& message,
                   const link::BoilerModel& boiler, const CommandFixes& fixes) {
    Order order;
    const std::optional<Incoming> command = command_of(message, recipient, settings, fixes.mqtt);
    if (!command.has_value()) {
        return order;
    }
    if (message.retained && is_ignored_if_kept(*command, fixes.mqtt)) {
        order.kind = Order::Kind::KeptCommand;
        return order;
    }
    const std::string_view payload = control::without_blanks(message.payload);
    const Circumstances now{.boiler = &boiler, .fixes = &fixes.mqtt};
    switch (*command) {
        case Incoming::RoomTemperature:
            return temperature_order(Order::Kind::RoomTemperature, number_in(payload));
        case Incoming::OutsideTemperature:
            return temperature_order(Order::Kind::OutsideTemperature, number_in(payload));
        case Incoming::RoomSetpoint:
            return temperature_order(Order::Kind::RoomSetpoint, setpoint_in(payload, settings, *command, now));
        case Incoming::Config:
            return take_config(settings, payload, fixes.settings);
        case Incoming::Schedule:
            order.refusal = take_schedule(settings, payload, fixes.settings);
            break;
        case Incoming::Integral:
            order.kind = Order::Kind::IntegralMessage;
            break;
        case Incoming::DisplayOn:
            order.kind = Order::Kind::DisplayOn;
            break;
        case Incoming::DisplayDim:
            order.kind = Order::Kind::DisplayDim;
            break;
        case Incoming::DisplayOff:
            order.kind = Order::Kind::DisplayOff;
            break;
        case Incoming::Boost:
        case Incoming::Preset:
        case Incoming::Hold:
            return fixes.mqtt.boost_from_mqtt ? take_hold(settings, *command, payload, recipient.hold, fixes.schedule)
                                              : order;
        default:
            order.number_ignored = !take_setting(settings, *command, payload, now);
    }
    return order;
}

}  // namespace ot3::mqtt
