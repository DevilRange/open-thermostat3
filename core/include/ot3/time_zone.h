#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ot3 {

/// A time zone from a POSIX rule such as "CET-1CEST,M3.5.0,M10.5.0/3" (setting Tz; spec 03b, 4.3).
///
/// "Local seconds" count from 1970-01-01 00:00 on the clock on the wall, without a gap or a repetition: they are the
/// date and time that a clock shows, not a moment.
class TimeZone {
public:
    /// UTC.
    TimeZone() = default;

    /// Nothing if the text is not a complete rule. A zone with summer time but without dates changes like in the USA
    /// (second Sunday in March, first Sunday in November), the usual meaning of such a rule.
    [[nodiscard]] static std::optional<TimeZone> parse(std::string_view rule);

    [[nodiscard]] std::int64_t local_from_unix(std::int64_t unix_s) const;
    /// The moment at which the clock shows this time. In the hour that is missing in spring: as if summer time had not
    /// begun yet, so 02:30 is the moment that is called 03:30. In the hour that comes twice in autumn: the second one.
    [[nodiscard]] std::int64_t unix_from_local(std::int64_t local_s) const;

private:
    class Reader;

    /// The day of the year on which the clock changes, and when on that day (on the clock before the change).
    struct Change {
        enum class Kind : std::uint8_t { WeekdayOfMonth, DayWithoutLeapDay, DayOfYear };
        Kind kind = Kind::WeekdayOfMonth;
        std::uint16_t day = 0;  ///< weekday, 0 = Sunday; or the day of the year
        std::uint8_t week = 0;  ///< 1 to 5, 5 = the last one
        std::uint8_t month = 0;
        std::int32_t time_s = 0;
    };

    /// Local seconds of the change in this year.
    [[nodiscard]] static std::int64_t in_year(const Change& change, std::chrono::year year);

    std::int32_t standard_offset_s_ = 0;  ///< local time minus UTC
    std::int32_t summer_offset_s_ = 0;
    bool has_summer_ = false;
    Change summer_begins_;
    Change summer_ends_;
};

}  // namespace ot3
