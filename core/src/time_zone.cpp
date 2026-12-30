#include "ot3/time_zone.h"

#include "ot3/calendar.h"

namespace ot3 {

namespace {

constexpr std::int32_t kSecondsPerHour = 3600;

// Not inlined: with the checks of the test builds the calendar objects take a lot of stack.
[[gnu::noinline]] std::chrono::year year_of(std::int64_t local_s) {
    return std::chrono::year_month_day(std::chrono::sys_days(std::chrono::days(day_of(local_s)))).year();
}

/// The first day of a month. Month 13 is January of the next year.
[[gnu::noinline]] std::int64_t first_day(std::chrono::year year, unsigned month) {
    const std::chrono::year_month in_january(year, std::chrono::January);
    return std::chrono::sys_days((in_january + std::chrono::months(month - 1)) / 1).time_since_epoch().count();
}

}  // namespace

std::int64_t TimeZone::in_year(const Change& change, std::chrono::year year) {
    std::int64_t date = first_day(year, 1);
    switch (change.kind) {
        case Change::Kind::WeekdayOfMonth: {
            const std::int64_t first = first_day(year, change.month);
            date = first + positive_remainder(change.day - weekday_of(first), kDaysPerWeek) +
                   ((change.week - 1) * kDaysPerWeek);
            if (date >= first_day(year, change.month + 1U)) {
                date -= kDaysPerWeek;  // week 5 means the last one, also if there are only four
            }
            break;
        }
        case Change::Kind::DayWithoutLeapDay: {
            constexpr unsigned kLastDayOfFebruary = 59;
            date += change.day - (year.is_leap() && change.day > kLastDayOfFebruary ? 0 : 1);
            break;
        }
        case Change::Kind::DayOfYear:
            date += change.day;
            break;
    }
    return (date * kSecondsPerDay) + change.time_s;
}

std::int64_t TimeZone::local_from_unix(std::int64_t unix_s) const {
    const std::int64_t standard_s = unix_s + standard_offset_s_;
    if (!has_summer_) {
        return standard_s;
    }
    const std::chrono::year year = year_of(standard_s);
    const std::int64_t begin_unix_s = in_year(summer_begins_, year) - standard_offset_s_;
    const std::int64_t end_unix_s = in_year(summer_ends_, year) - summer_offset_s_;
    // South of the equator summer lasts over the turn of the year.
    const bool summer = begin_unix_s < end_unix_s ? unix_s >= begin_unix_s && unix_s < end_unix_s
                                                  : unix_s >= begin_unix_s || unix_s < end_unix_s;
    return summer ? unix_s + summer_offset_s_ : standard_s;
}

std::int64_t TimeZone::unix_from_local(std::int64_t local_s) const {
    if (!has_summer_) {
        return local_s - standard_offset_s_;
    }
    // From the first time that only summer time shows to the first one that standard time shows (again).
    const std::int32_t step_s = summer_offset_s_ - standard_offset_s_;
    const std::chrono::year year = year_of(local_s);
    const std::int64_t begin_s = in_year(summer_begins_, year) + step_s;
    const std::int64_t end_s = in_year(summer_ends_, year) - step_s;
    const bool summer = begin_s < end_s ? local_s >= begin_s && local_s < end_s : local_s >= begin_s || local_s < end_s;
    return local_s - (summer ? summer_offset_s_ : standard_offset_s_);
}

/// Reads the parts of a rule from the front. Every function returns false, or nothing, if the part is not there.
class TimeZone::Reader {
public:
    explicit Reader(std::string_view rule) : rest_(rule) {}

    [[nodiscard]] bool at_end() const { return rest_.empty(); }

    bool take(char expected) {
        if (!rest_.starts_with(expected)) {
            return false;
        }
        rest_.remove_prefix(1);
        return true;
    }

    /// At least three letters, or anything between < and >.
    [[nodiscard]] bool name() {
        constexpr std::size_t kShortest = 3;
        const bool quoted = take('<');
        std::size_t length = 0;
        while (length < rest_.size() && (is_letter(rest_[length]) || (quoted && rest_[length] != '>'))) {
            ++length;
        }
        rest_.remove_prefix(length);
        return length >= kShortest && (!quoted || take('>'));
    }

    [[nodiscard]] std::optional<std::int32_t> number(std::int32_t lowest, std::int32_t highest) {
        constexpr std::int32_t kBase = 10;
        std::int32_t value = 0;
        std::size_t digits = 0;
        while (digits < rest_.size() && rest_[digits] >= '0' && rest_[digits] <= '9' && value <= highest) {
            value = (value * kBase) + (rest_[digits] - '0');
            ++digits;
        }
        rest_.remove_prefix(digits);
        return digits > 0 && value >= lowest && value <= highest ? std::optional(value) : std::nullopt;
    }

    /// [+-]hours[:minutes[:seconds]] in seconds.
    [[nodiscard]] std::optional<std::int32_t> time(std::int32_t most_hours) {
        constexpr std::int32_t kLastOfSixty = 59;
        const bool negative = take('-');
        if (!negative) {
            take('+');
        }
        const std::optional<std::int32_t> hours = number(0, most_hours);
        const std::optional<std::int32_t> minutes = take(':') ? number(0, kLastOfSixty) : 0;
        const std::optional<std::int32_t> seconds = take(':') ? number(0, kLastOfSixty) : 0;
        if (!hours.has_value() || !minutes.has_value() || !seconds.has_value()) {
            return std::nullopt;
        }
        const std::int32_t total = (*hours * kSecondsPerHour) + (*minutes * kSecondsPerMinute) + *seconds;
        return negative ? -total : total;
    }

    [[nodiscard]] bool offset_follows() const { return !rest_.empty() && !rest_.starts_with(','); }

    /// Local time minus UTC. The rule has it the other way round: CET-1 is one hour ahead.
    [[nodiscard]] bool offset(std::int32_t& local_minus_utc_s) {
        constexpr std::int32_t kMostHours = 24;
        const std::optional<std::int32_t> behind_utc_s = time(kMostHours);
        local_minus_utc_s = -behind_utc_s.value_or(0);
        return behind_utc_s.has_value();
    }

    /// Date and time of a change. The time may be up to a week before or after the day, as in RFC 8536.
    [[nodiscard]] bool change(Change& result) {
        constexpr std::int32_t kMostHours = 167;
        constexpr std::int32_t kUsualTime = 2 * kSecondsPerHour;
        if (!date(result)) {
            return false;
        }
        const std::optional<std::int32_t> time_s = take('/') ? time(kMostHours) : kUsualTime;
        result.time_s = time_s.value_or(0);
        return time_s.has_value();
    }

private:
    [[nodiscard]] static bool is_letter(char character) {
        return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z');
    }

    [[nodiscard]] bool date(Change& result) {
        if (take('M')) {
            return weekday_of_month(result);
        }
        constexpr std::int32_t kDaysInYear = 365;
        const bool without_leap_day = take('J');
        const std::optional<std::int32_t> day = number(without_leap_day ? 1 : 0, kDaysInYear);
        result.kind = without_leap_day ? Change::Kind::DayWithoutLeapDay : Change::Kind::DayOfYear;
        result.day = static_cast<std::uint16_t>(day.value_or(0));
        return day.has_value();
    }

    [[nodiscard]] bool weekday_of_month(Change& result) {
        constexpr std::int32_t kMonths = 12;
        constexpr std::int32_t kLastWeek = 5;
        constexpr std::int32_t kSaturday = 6;
        const std::optional<std::int32_t> month = number(1, kMonths);
        const std::optional<std::int32_t> week = take('.') ? number(1, kLastWeek) : std::nullopt;
        const std::optional<std::int32_t> day = take('.') ? number(0, kSaturday) : std::nullopt;
        if (!month.has_value() || !week.has_value() || !day.has_value()) {
            return false;
        }
        result.kind = Change::Kind::WeekdayOfMonth;
        result.month = static_cast<std::uint8_t>(*month);
        result.week = static_cast<std::uint8_t>(*week);
        result.day = static_cast<std::uint16_t>(*day);
        return true;
    }

    std::string_view rest_;
};

std::optional<TimeZone> TimeZone::parse(std::string_view rule) {
    constexpr std::string_view kUsualDates = ",M3.2.0,M11.1.0";
    Reader reader(rule);
    TimeZone zone;
    if (!reader.name() || !reader.offset(zone.standard_offset_s_)) {
        return std::nullopt;
    }
    if (reader.at_end()) {
        return zone;
    }
    zone.has_summer_ = true;
    zone.summer_offset_s_ = zone.standard_offset_s_ + kSecondsPerHour;
    if (!reader.name() || (reader.offset_follows() && !reader.offset(zone.summer_offset_s_))) {
        return std::nullopt;
    }
    if (reader.at_end()) {
        reader = Reader(kUsualDates);
    }
    const bool complete = reader.take(',') && reader.change(zone.summer_begins_) && reader.take(',') &&
                          reader.change(zone.summer_ends_) && reader.at_end();
    return complete ? std::optional(zone) : std::nullopt;
}

}  // namespace ot3
