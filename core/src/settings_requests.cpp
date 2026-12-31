#include "ot3/settings_requests.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>

#include "ot3/json_reader.h"
#include "ot3/json_text.h"
#include "ot3/json_writer.h"
#include "ot3/room_limits.h"
#include "ot3/room_source_names.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_config.h"
#include "ot3/settings_effects.h"

namespace ot3::settings {

namespace {

constexpr std::int32_t kFullModulation = 100;

constexpr std::int32_t kBluetooth = 2;

// Functions marked noinline keep their stack frames apart, so that the frames of a request do not add up in one.

/// The member if it is a whole number from 0 to 255.
[[gnu::noinline]] std::optional<std::int32_t> byte_member(const JsonBody& body, std::string_view name) {
    constexpr std::int64_t kLargest = 255;
    const std::optional<std::int64_t> whole = whole_of(find_member(body, name));
    if (!whole.has_value() || *whole < 0 || *whole > kLargest) {
        return std::nullopt;
    }
    return static_cast<std::int32_t>(*whole);
}

/// Stores a text as it reads and any other value as JSON text.
[[gnu::noinline]] Refusal take_as_text(Settings& settings, Id id, const JsonValue& value,
                                       const SettingsDeviations& fixes) {
    const std::span<char> buffer = settings.text_buffer();
    const JsonReading reading = reading_with(JsonReading::SlipsAllowed, fixes);
    const std::optional<std::size_t> length =
        value.type == JsonValue::Type::Text ? decode_text(value, buffer) : write_compact(value, buffer, reading);
    if (!length.has_value()) {
        return Refusal::NoRoom;
    }
    if (id == Id::Schedule && fixes.schedule_checked && !is_schedule(std::string_view(buffer.data(), *length))) {
        return Refusal::NoSchedule;
    }
    if (id == Id::Schedule && !is_usable(id, std::string_view(buffer.data(), *length), fixes)) {
        return Refusal::ScheduleTooLong;
    }
    if (id == Id::BleSensorAddr && !is_usable(id, std::string_view(buffer.data(), *length), fixes)) {
        return Refusal::SensorAddress;
    }
    settings.take_text(id, *length);
    return Refusal::None;
}

/// The address of the Bluetooth sensor. In the original a missing one is stored as the text "null".
[[gnu::noinline]] Refusal take_address(Settings& settings, const JsonValue& address, const SettingsDeviations& fixes) {
    const bool is_address = address.type == JsonValue::Type::Text && !text_equals(address.raw, "");
    if (is_address || !fixes.sensor_address_kept) {
        return take_as_text(settings, Id::BleSensorAddr, address, fixes);
    }
    return is_sensor_address(settings.get<Id::BleSensorAddr>()) ? Refusal::None : Refusal::NoSensorAddress;
}

[[gnu::noinline]] bool take_zone_values(Settings& settings, const JsonValue& number, const JsonValue& rule) {
    const std::optional<std::int64_t> whole = whole_of(number);
    const bool taken = whole.has_value() && std::in_range<std::int32_t>(*whole) && take_value(settings, Id::Tz, rule);
    if (taken) {
        settings.set<Id::TzId>(static_cast<std::int32_t>(*whole));
    }
    return taken;
}

/// The number of the time zone is for the page only, the rule is what counts. Either one alone changes nothing.
[[gnu::noinline]] void take_time_zone(Settings& settings, const JsonBody& body, NotTaken& not_taken) {
    const JsonValue number = find_member(body, "tz_id");
    const JsonValue rule = find_member(body, "tz");
    const bool taken = take_zone_values(settings, number, rule);
    not_taken.note("tz_id", number, taken);
    not_taken.note("tz", rule, taken);
}

/// The same rule as for a stored one at the start.
[[gnu::noinline]] bool is_refused_target(const Settings& settings, Id id, const Value& value,
                                         const SettingsDeviations& fixes) {
    return id == Id::RoomSp && fixes.senseless_refused && is_target_too_high(settings, *std::get_if<float>(&value));
}

/// False if the value cannot be used.
[[gnu::noinline]] bool restore(Settings& settings, Id id, const JsonValue& value, const SettingsDeviations& fixes) {
    std::optional<Value> read = read_value(settings, id, value);
    if (!read.has_value() && type_of(id) == Type::Number && !fixes.finite_numbers_only) {
        read = any_number_of(value);
    }
    const bool usable =
        read.has_value() && is_usable(id, *read, fixes) && !is_refused_target(settings, id, *read, fixes);
    if (usable) {
        take_read_value(settings, id, *read);
        announce_learned_value(settings, id);
    }
    return usable;
}

[[gnu::noinline]] void restore_member(Settings& settings, const JsonBody& body, const Row& row,
                                      const SettingsDeviations& fixes, RestoreOutcome& outcome) {
    const JsonValue value = find_member(body, row.key);
    const bool taken = restore(settings, row.id, value, fixes);
    outcome.skipped[index_of(row.id)] = !taken && fixes.backup_checked && value.type != JsonValue::Type::Null;
}

/// RoomSpMin and RoomSpMax as they are, not in order as room_limits() gives them.
struct LimitsAsSet {
    std::uint8_t lowest = 0;
    std::uint8_t highest = 0;

    friend bool operator==(const LimitsAsSet&, const LimitsAsSet&) = default;
};

LimitsAsSet limits_as_set(const Settings& settings) {
    return {.lowest = settings.get<Id::RoomSpMin>(), .highest = settings.get<Id::RoomSpMax>()};
}

/// Puts the limits of the room setpoint back if new ones are equal or the wrong way round.
[[gnu::noinline]] void check_room_limits(Settings& settings, const LimitsAsSet& before, RestoreOutcome& outcome) {
    const LimitsAsSet now = limits_as_set(settings);
    if (now == before || now.lowest < now.highest) {
        return;
    }
    settings.set<Id::RoomSpMin>(before.lowest);
    settings.set<Id::RoomSpMax>(before.highest);
    outcome.skipped[index_of(Id::RoomSpMin)] = true;
    outcome.skipped[index_of(Id::RoomSpMax)] = true;
}

[[gnu::noinline]] Refusal take_max_modulation(Settings& settings, const JsonBody& body) {
    const std::optional<std::int32_t> level = byte_member(body, "maxRelModLevel");
    if (!level.has_value()) {
        return Refusal::ModulationMissing;
    }
    const std::optional<bool> repeat = flag_of(find_member(body, "loopMaxRelModLevel"));
    if (!repeat.has_value()) {
        return Refusal::LoopFlagMissing;
    }
    if (*level > kFullModulation) {
        return Refusal::ModulationRange;
    }
    settings.set<Id::ModLevel>(*level);
    settings.set<Id::LoopMaxModLvl>(*repeat);
    return Refusal::None;
}

[[gnu::noinline]] Refusal take_member_id(Settings& settings, const JsonBody& body) {
    const std::optional<std::int32_t> member_id = byte_member(body, "memberId");
    if (!member_id.has_value()) {
        return Refusal::MemberIdMissing;
    }
    settings.set<Id::MemberId>(*member_id);
    return Refusal::None;
}

[[gnu::noinline]] Refusal take_sensor_config(Settings& settings, const JsonBody& body,
                                             const SettingsDeviations& fixes) {
    const JsonValue mode = find_member(body, "mode");
    const auto* const name = std::ranges::find_if(kRoomSourceNames, [&mode](std::string_view source) {
        return mode.type == JsonValue::Type::Text && text_equals(mode.raw, source);
    });
    if (name == kRoomSourceNames.end()) {
        return fixes.left_out_told ? Refusal::SensorMode : Refusal::None;
    }
    const auto source = static_cast<std::int32_t>(name - kRoomSourceNames.begin());
    if (source == kBluetooth) {
        const Refusal refusal = take_address(settings, find_member(body, "selectedDevice"), fixes);
        if (refusal != Refusal::None) {
            return refusal;
        }
    }
    settings.set<Id::TempSource>(source);
    return Refusal::None;
}

/// Everything of the request but the schedule itself.
[[gnu::noinline]] void take_other_fields(Settings& settings, const JsonBody& body, NotTaken& not_taken) {
    take_time_zone(settings, body, not_taken);
    const JsonValue on = find_member(body, "skd_en");
    not_taken.note("skd_en", on, take_value(settings, Id::ScheduleEn, on));
}

[[gnu::noinline]] Refusal take_schedule(Settings& settings, const JsonBody& body, const SettingsDeviations& fixes) {
    const JsonValue schedule = find_member(body, "skd");
    return schedule.type == JsonValue::Type::Null ? Refusal::None
                                                  : take_as_text(settings, Id::Schedule, schedule, fixes);
}

}  // namespace

Refusal save_max_modulation(Settings& settings, std::string_view text, const SettingsDeviations& fixes) {
    const JsonBody body{text, reading_with(JsonReading::SlipsAllowed, fixes)};
    return is_refused(body, fixes) ? Refusal::BrokenJson : take_max_modulation(settings, body);
}

Refusal save_member_id(Settings& settings, std::string_view text, const SettingsDeviations& fixes) {
    const JsonBody body{text, reading_with(JsonReading::SlipsAllowed, fixes)};
    return is_refused(body, fixes) ? Refusal::BrokenJson : take_member_id(settings, body);
}

Refusal save_sensor_config(Settings& settings, std::string_view text, const SettingsDeviations& fixes) {
    const JsonBody body{text, reading_with(JsonReading::SlipsAllowed, fixes)};
    return is_refused(body, fixes) ? Refusal::BrokenJson : take_sensor_config(settings, body, fixes);
}

ScheduleOutcome save_schedule(Settings& settings, std::string_view text, const SettingsDeviations& fixes) {
    const JsonBody body{text, reading_with(JsonReading::SlipsAllowed, fixes)};
    ScheduleOutcome outcome;
    outcome.refusal = is_refused(body, fixes) ? Refusal::BrokenJson : take_schedule(settings, body, fixes);
    if (outcome.refusal == Refusal::None) {
        take_other_fields(settings, body, outcome.not_taken);
    }
    if (!fixes.left_out_told) {
        outcome.not_taken.forget_all();
    }
    return outcome;
}

namespace {

[[gnu::noinline]] bool has_member(const JsonBody& body, Id id) {
    return find_member(body, row_of(id).key).type != JsonValue::Type::Null;
}

/// F10: a file of the original has no PID floor, and one of ours neither while nobody had chosen it. It means none, and
/// not the floor that this thermostat happens to have. It counts as not chosen, so that the page can ask a user of the
/// PID floor patch (F11, A.5). The console sends single settings the same way: only a file has Kp and Ki.
[[gnu::noinline]] void take_missing_floor(Settings& settings, const JsonBody& body) {
    const bool is_file = has_member(body, Id::PidKp) && has_member(body, Id::PidKi);
    if (is_file && !has_member(body, Id::PidFloor) && settings.get<Id::PidFloor>() != 0.0F) {
        settings.set<Id::PidFloor>(0.0F);
        settings.mark_unset(Id::PidFloor);
    }
}

}  // namespace

RestoreOutcome restore_backup(Settings& settings, std::string_view text, const SettingsDeviations& fixes) {
    const JsonBody body{text, reading_with(JsonReading::SlipsAllowed, fixes)};
    RestoreOutcome outcome;
    if (is_refused(body, fixes)) {
        outcome.refusal = Refusal::BrokenJson;
        return outcome;
    }
    const LimitsAsSet limits_before = limits_as_set(settings);
    for (const Row& row : kTable) {
        if (row.id != Id::RoomSp) {
            restore_member(settings, body, row, fixes, outcome);
        }
    }
    if (fixes.room_limits_checked) {
        check_room_limits(settings, limits_before, outcome);
    }
    restore_member(settings, body, row_of(Id::RoomSp), fixes, outcome);  // needs the highest limit that counts now
    take_missing_floor(settings, body);
    put_right(settings, fixes);
    outcome.page_is_open = settings.get<Id::WebAuthEn>() && !login_is_on(settings, fixes);
    return outcome;
}

bool is_heating_mode(std::string_view mode) {
    constexpr std::array<std::string_view, 4> kModes = {"off", "heat", "manual", "cool"};
    return std::ranges::find(kModes, mode) != kModes.end();
}

bool is_hot_water_mode(std::string_view mode) {
    return mode == "off" || mode == "water";
}

bool set_heating_mode(Settings& settings, std::string_view mode) {
    return is_heating_mode(mode) && settings.set(Id::ChMode, mode);
}

bool set_hot_water_mode(Settings& settings, std::string_view mode) {
    return is_hot_water_mode(mode) && settings.set(Id::DhwMode, mode);
}

}  // namespace ot3::settings
