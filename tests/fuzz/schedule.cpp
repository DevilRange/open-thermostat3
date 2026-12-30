#include "ot3/schedule.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/hold.h"
#include "ot3/schedule_edit.h"
#include "ot3/schedule_text.h"
#include "ot3/settings_checks.h"
#include "ot3/time_zone.h"
#include "plan_in_memory.h"

namespace {

using namespace ot3::schedule;
using ot3::TimeZone;
using ot3::test::Accepted;
using ot3::test::require;

Accepted zone_read("time zone read");
Accepted point_found("point of the schedule found");
Accepted entry_added("entry added");
Accepted entry_removed("entry removed");
Accepted hold_read("hold read");

struct Case {
    std::int64_t now_s = 0;
    TimeZone zone;
    std::string_view schedule;
};

/// The input is 4 bytes of time, the time zone up to the first zero, the schedule.
Case read_case(std::string_view input) {
    constexpr std::size_t kTimeBytes = 4;
    Case result;
    for (const char byte : input.substr(0, kTimeBytes)) {
        result.now_s = (result.now_s * 256) + static_cast<unsigned char>(byte);
    }
    input.remove_prefix(std::min(kTimeBytes, input.size()));
    const std::size_t end = std::min(input.find('\0'), input.size());
    const auto zone = TimeZone::parse(input.substr(0, end));
    zone_read.count_if(zone.has_value());
    result.zone = zone.value_or(TimeZone());
    result.schedule = input.substr(std::min(end + 1, input.size()));
    return result;
}

/// Lets schedule and hold run with this text. Every byte of the input is also an event or a step of time.
void run_house(const Case& input, std::string_view events) {
    using ot3::settings::Id;
    constexpr std::size_t kMostEvents = 200;
    const ScheduleDeviations fixes;
    const auto settings = std::make_unique<ot3::settings::Settings>();
    ot3::test::PlanInMemory storage;
    if (!settings->set(Id::Schedule, input.schedule)) {
        return;
    }
    settings->set<Id::ScheduleEn>(true);
    Hold hold(fixes);
    Schedule schedule(*settings, storage, fixes);
    std::uint32_t now_ms = 0;
    std::int64_t unix_s = input.now_s;
    for (const char event : events.substr(0, kMostEvents)) {
        const auto number = static_cast<unsigned char>(event);
        const std::uint32_t step_s = 20U << (number % 12U);
        now_ms += step_s * 1000U;
        unix_s += step_s;
        if (number >= 200U) {
            const HoldRequest request{
                .mode = static_cast<HoldMode>(number % 4U), .temperature_c = std::nullopt, .minutes = number - 200U};
            require(hold.request(request, *settings, storage, unix_s) == ot3::settings::Refusal::None);
        } else if (number >= 180U) {
            settings->set<Id::ScheduleEn>(number % 2U == 0U);
        } else if (number >= 160U) {
            unix_s -= static_cast<std::int64_t>(number) * 100;
        }
        hold.pass(*settings, storage, now_ms, unix_s);
        schedule.pass(*settings, hold, storage,
                      {.now_ms = now_ms,
                       .unix_s = unix_s,
                       .room_c = 20.0F,
                       .room_known = true,
                       .on_fallback = false,
                       .is_corrected = false,
                       .outside_c = NAN});
        const float room_c = settings->get<Id::RoomSp>();
        require(room_c >= 5.0F && room_c <= 30.0F);
    }
}

/// Those that never act count, too.
std::size_t entries_on(std::string_view schedule, std::int64_t weekday) {
    DayEntries entries(schedule, weekday, {});
    std::size_t count = 0;
    while (entries.next().has_value()) {
        ++count;
    }
    return count;
}

/// Adds an entry and takes one away, as the page on the display does. Everything else stays.
void edit(std::string_view schedule, std::int64_t now_s) {
    constexpr std::int64_t kDays = 7;
    constexpr std::int64_t kMinutes = 1440;
    const std::int64_t chosen = now_s % kDays;
    NewEntry entry{.weekdays = {}, .minute = static_cast<std::int32_t>(now_s % kMinutes), .value_c = 21.5F};
    entry.weekdays.at(static_cast<std::size_t>(chosen)) = true;
    std::string longer(ot3::Storage::kLongestText, ' ');
    if (const auto length = with_entry(schedule, entry, longer, {})) {
        entry_added.count_if(true);
        longer.resize(*length);
        require(ot3::settings::is_schedule(longer));
        for (std::int64_t day = 0; day < kDays; ++day) {
            require(entries_on(longer, day) == entries_on(schedule, day) + (day == chosen ? 1U : 0U));
        }
    }
    std::string shorter(ot3::Storage::kLongestText, ' ');
    const std::size_t count = entries_on(schedule, chosen);
    if (const auto length = without_entry(schedule, chosen, count / 2, shorter, {})) {
        entry_removed.count_if(true);
        shorter.resize(*length);
        require(ot3::settings::is_schedule(shorter));
        for (std::int64_t day = 0; day < kDays; ++day) {
            require(entries_on(shorter, day) + (day == chosen ? 1U : 0U) == entries_on(schedule, day));
        }
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    constexpr std::int64_t kHour = 3600;
    constexpr std::int64_t kMostAheadS = 25 * kHour;            // offsets go up to 24:59:59
    constexpr std::int64_t kMostAwayS = (8 * 24 + 50) * kHour;  // 7 days, the day itself, two offsets
    const Case input = read_case({reinterpret_cast<const char*>(data), size});
    require(std::abs(input.zone.local_from_unix(input.now_s) - input.now_s) <= kMostAheadS);

    for (const bool any_order : {false, true}) {
        const ScheduleDeviations fixes{.entries_in_any_order = any_order};
        const auto next = next_point(input.schedule, input.zone, input.now_s, fixes);
        require(!next.has_value() || std::isfinite(next->value_c));
        point_found.count_if(next.has_value());
        require(!next.has_value() || std::abs(next->unix_s - input.now_s) <= kMostAwayS);
        const auto in_force = point_in_force(input.schedule, input.zone, input.now_s, fixes);
        require(!in_force.has_value() || std::isfinite(in_force->value_c));
        require(!in_force.has_value() ||
                (in_force->unix_s <= input.now_s && in_force->unix_s >= input.now_s - kMostAwayS));
    }
    run_house(input, {reinterpret_cast<const char*>(data), size});
    edit(input.schedule, input.now_s);

    const SentHold sent = read_hold_request(input.schedule, {});
    hold_read.count_if(sent.refusal == ot3::settings::Refusal::None);
    require(sent.request.minutes <= 129600);
    return 0;
}
