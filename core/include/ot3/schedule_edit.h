#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/calendar.h"
#include "ot3/schedule_deviations.h"
#include "ot3/schedule_text.h"

/// Changes to the text of the weekly schedule, as the page on the display makes them (spec 05d, sections 10 and 11).
/// The whole text is written anew, like a schedule that was sent as an object (json_writer.h). Entries that the
/// schedule cannot use stay in it. Each function returns the length of the new text in `target`, which must not overlap
/// the old one; nothing if it does not fit there, or if the old one is no object.
namespace ot3::schedule {

/// Without the entry `number` of this day (0 = Sunday), counted from 0 in the order of DayEntries. Nothing if there is
/// no such entry.
[[nodiscard]] std::optional<std::size_t> without_entry(std::string_view schedule, std::int64_t weekday,
                                                       std::size_t number, std::span<char> target,
                                                       const ScheduleDeviations& fixes);

struct NewEntry {
    std::array<bool, kDaysPerWeek> weekdays{};  ///< on which days, 0 = Sunday
    std::int32_t minute = 0;                    ///< of the day
    float value_c = 0.0F;
};

/// With one more entry on each of these days, behind those that are not later: entries of the same time stay, and the
/// new one comes after them. All seven days are in the text afterwards, as in the original. An empty text is an empty
/// schedule.
[[nodiscard]] std::optional<std::size_t> with_entry(std::string_view schedule, const NewEntry& entry,
                                                    std::span<char> target, const ScheduleDeviations& fixes);

}  // namespace ot3::schedule
