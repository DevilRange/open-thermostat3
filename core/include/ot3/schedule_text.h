#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/json_reader.h"
#include "ot3/schedule_deviations.h"
#include "ot3/time_zone.h"

/// The weekly schedule as text (setting Schedule; spec 03b, 4.1):
/// {"mo":[{"t":"07:00","v":21},{"t":"22:30","v":16.5}],"tu":[], ...}
namespace ot3::schedule {

/// An entry of a day, also one that never acts (docs/design-decisions.md, 69).
struct Entry {
    static constexpr std::int32_t kNoTime = 24 * 60;  ///< later than every minute of a day

    std::int32_t minute = kNoTime;  ///< of the day
    float value_c = 0.0F;           ///< as written, without limits; 0 if there is none
    bool is_usable = false;         ///< has a time and a value
    std::string_view written;       ///< the whole entry as it stands in the text
};

/// How the text names a day, 0 = Sunday.
[[nodiscard]] std::string_view day_name(std::int64_t weekday);

/// A minute of the day as "06:30".
inline constexpr std::size_t kClockTextLength = 5;
using ClockText = std::array<char, kClockTextLength>;
[[nodiscard]] ClockText clock_text(std::int32_t minute_of_day);

/// The entries of one day in the order of the text. A day counts only as a list and an entry only as an object, not as
/// a text in quotes that looks like one (run with the original; docs/design-decisions.md, 69).
class DayEntries {
public:
    /// `weekday`: 0 = Sunday.
    DayEntries(std::string_view schedule, std::int64_t weekday, const ScheduleDeviations& fixes);

    /// Every entry, for those who show or edit the schedule.
    [[nodiscard]] std::optional<Entry> next();
    /// What the schedule goes by.
    [[nodiscard]] std::optional<Entry> next_usable();

private:
    JsonItems items_;
    bool finite_only_;
};

/// A schedule point: an entry on a certain day.
struct Point {
    std::int64_t unix_s = 0;
    float value_c = 0.0F;

    friend bool operator==(const Point&, const Point&) = default;
};

/// The point to wait for: today the first entry that is not before the current minute, else the first entry of the
/// first of the next 7 days that has one. Nothing if there is no entry, or if the text is not JSON.
[[nodiscard]] std::optional<Point> next_point(std::string_view schedule, const TimeZone& zone, std::int64_t now_s,
                                              const ScheduleDeviations& fixes);

/// The point whose value applies now: of the last day, up to 7 days ago, that has an entry not after now, the last such
/// entry (vectors 03-schedule.json).
[[nodiscard]] std::optional<Point> point_in_force(std::string_view schedule, const TimeZone& zone, std::int64_t now_s,
                                                  const ScheduleDeviations& fixes);

}  // namespace ot3::schedule
