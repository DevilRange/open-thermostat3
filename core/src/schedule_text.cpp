#include "ot3/schedule_text.h"

#include <algorithm>
#include <array>
#include <span>

#include "ot3/calendar.h"
#include "ot3/json_text.h"

namespace ot3::schedule {

namespace {

/// Slips are allowed in a request, but not stored (SettingsDeviations::schedule_checked).
constexpr JsonReading kStored = JsonReading::AsTheOriginal;

constexpr std::int32_t kNoNumber = -1;

[[gnu::noinline]] JsonValue stored_member(std::string_view object, std::string_view name) {
    return find_member({object, kStored}, name);
}

/// Digits up to the first other character, which is read too: `after`, 0 at the end. Blanks and a plus may stand before
/// them, as for "%d" in C. kNoNumber without digits or if the number is too large. Not inlined, like others here, to
/// keep the stack of the test builds small.
[[gnu::noinline]] std::int32_t read_number(JsonCharacters& characters, std::int32_t largest, char& after) {
    constexpr std::int32_t kBase = 10;
    constexpr std::string_view kBlanks = " \t\n\v\f\r";
    std::int32_t value = kNoNumber;
    after = characters.next().value_or('\0');
    while (kBlanks.find(after) != std::string_view::npos) {
        after = characters.next().value_or('\0');
    }
    if (after == '+') {
        after = characters.next().value_or('\0');
    }
    while (after >= '0' && after <= '9') {
        value = (std::max<std::int32_t>(value, 0) * kBase) + (after - '0');
        if (value > largest) {
            return kNoNumber;
        }
        after = characters.next().value_or('\0');
    }
    return value;
}

/// The minute of the day of an entry with a time like "07:00" or "7:5". What follows the minutes does not matter.
[[gnu::noinline]] std::optional<std::int32_t> read_minute(std::string_view item) {
    constexpr std::int32_t kLastHour = 23;
    constexpr std::int32_t kLastMinute = 59;
    constexpr std::int32_t kMinutesPerHour = 60;
    const JsonValue time = stored_member(item, "t");
    if (time.type != JsonValue::Type::Text) {
        return std::nullopt;
    }
    JsonCharacters characters(time.raw);
    char after = '\0';
    const std::int32_t hour = read_number(characters, kLastHour, after);
    if (hour == kNoNumber || after != ':') {
        return std::nullopt;
    }
    const std::int32_t minute = read_number(characters, kLastMinute, after);
    return minute == kNoNumber ? std::nullopt : std::optional((hour * kMinutesPerHour) + minute);
}

[[gnu::noinline]] Entry read_entry(std::string_view object, bool finite_only) {
    const std::optional<std::int32_t> minute = read_minute(object);
    const JsonValue value = stored_member(object, "v");
    const std::optional<float> value_c = finite_only ? number_of(value) : any_number_of(value);
    return {
        .minute = minute.value_or(Entry::kNoTime),
        .value_c = value_c.value_or(0.0F),
        .is_usable = minute.has_value() && value_c.has_value(),
        .written = object,
    };
}

/// Empty if the day is missing or no list.
std::string_view entries_of(std::string_view schedule, std::int64_t weekday) {
    const JsonValue day = stored_member(schedule, day_name(weekday));
    return day.type == JsonValue::Type::Array ? day.raw : std::string_view();
}

Point point_on(std::int64_t day, const Entry& entry, const TimeZone& zone) {
    return {
        .unix_s = zone.unix_from_local((day * kSecondsPerDay) + (std::int64_t{entry.minute} * kSecondsPerMinute)),
        .value_c = entry.value_c,
    };
}

/// The first entry of a day that is not before `minute`; of equal times the first in the text.
[[gnu::noinline]] std::optional<Entry> first_from(std::string_view schedule, std::int64_t day, std::int64_t minute,
                                                  const ScheduleDeviations& fixes) {
    DayEntries entries(schedule, weekday_of(day), fixes);
    std::optional<Entry> first;
    while (const std::optional<Entry> entry = entries.next_usable()) {
        if (entry->minute >= minute && (!first.has_value() || entry->minute < first->minute)) {
            first = entry;
            if (!fixes.entries_in_any_order) {
                break;
            }
        }
    }
    return first;
}

/// The last entry of the day that lies so many days back and is not after `now_s`; of equal times the last in the text.
[[gnu::noinline]] std::optional<Point> last_until(std::string_view schedule, std::int64_t days_back,
                                                  const TimeZone& zone, std::int64_t now_s,
                                                  const ScheduleDeviations& fixes) {
    const std::int64_t local_s = zone.local_from_unix(now_s);
    const std::int64_t minute = positive_remainder(local_s, kSecondsPerDay) / kSecondsPerMinute;
    const std::int64_t day = day_of(local_s) - days_back;
    const std::int64_t date =
        fixes.days_by_calendar ? day : day_of(zone.local_from_unix(now_s - (days_back * kSecondsPerDay)));
    DayEntries entries(schedule, weekday_of(day), fixes);
    std::optional<Point> last;
    std::int32_t last_minute = 0;
    while (const std::optional<Entry> entry = entries.next_usable()) {
        const Point point = point_on(date, *entry, zone);
        const bool is_past = fixes.days_by_calendar ? point.unix_s <= now_s : days_back > 0 || entry->minute <= minute;
        if (is_past && (!fixes.entries_in_any_order || entry->minute >= last_minute)) {
            last = point;
            last_minute = entry->minute;
        }
    }
    return last;
}

}  // namespace

std::string_view day_name(std::int64_t weekday) {
    constexpr std::array<std::string_view, kDaysPerWeek> kNames = {"su", "mo", "tu", "we", "th", "fr", "sa"};
    return std::span(kNames)[static_cast<std::size_t>(weekday)];
}

ClockText clock_text(std::int32_t minute_of_day) {
    constexpr std::int32_t kMinutesPerHour = 60;
    constexpr std::int32_t kTen = 10;
    const std::int32_t hour = minute_of_day / kMinutesPerHour;
    const std::int32_t minute = minute_of_day % kMinutesPerHour;
    return {
        static_cast<char>('0' + (hour / kTen)),   static_cast<char>('0' + (hour % kTen)),   ':',
        static_cast<char>('0' + (minute / kTen)), static_cast<char>('0' + (minute % kTen)),
    };
}

DayEntries::DayEntries(std::string_view schedule, std::int64_t weekday, const ScheduleDeviations& fixes)
    : items_(entries_of(schedule, weekday), kStored), finite_only_(fixes.finite_numbers_only) {}

std::optional<Entry> DayEntries::next() {
    while (const std::optional<JsonValue> item = items_.next()) {
        if (item->type == JsonValue::Type::Object) {
            return read_entry(item->raw, finite_only_);
        }
    }
    return std::nullopt;
}

std::optional<Entry> DayEntries::next_usable() {
    std::optional<Entry> entry = next();
    while (entry.has_value() && !entry->is_usable) {
        entry = next();
    }
    return entry;
}

std::optional<Point> next_point(std::string_view schedule, const TimeZone& zone, std::int64_t now_s,
                                const ScheduleDeviations& fixes) {
    if (!is_json(schedule, kStored)) {
        return std::nullopt;
    }
    const std::int64_t local_s = zone.local_from_unix(now_s);
    const std::int64_t today = day_of(local_s);
    std::int64_t first_minute = positive_remainder(local_s, kSecondsPerDay) / kSecondsPerMinute;
    for (std::int64_t day = today; day <= today + kDaysPerWeek; ++day) {
        if (const std::optional<Entry> entry = first_from(schedule, day, first_minute, fixes)) {
            return point_on(day, *entry, zone);
        }
        first_minute = 0;
    }
    return std::nullopt;
}

std::optional<Point> point_in_force(std::string_view schedule, const TimeZone& zone, std::int64_t now_s,
                                    const ScheduleDeviations& fixes) {
    if (!is_json(schedule, kStored)) {
        return std::nullopt;
    }
    for (std::int64_t days_back = 0; days_back <= kDaysPerWeek; ++days_back) {
        if (const std::optional<Point> point = last_until(schedule, days_back, zone, now_s, fixes)) {
            return point;
        }
    }
    return std::nullopt;
}

}  // namespace ot3::schedule
