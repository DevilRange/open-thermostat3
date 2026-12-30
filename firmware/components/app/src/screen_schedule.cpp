#include "screen_schedule.h"

#include <esp_log.h>

#include <algorithm>

#include "ot3/calendar.h"
#include "ot3/json_reader.h"
#include "ot3/schedule_edit.h"
#include "ot3/settings_checks.h"

namespace ot3::app {
namespace {

using settings::Id;

constexpr const char* kTag = "screen";

// The screen begins the week with Monday, the schedule counts from Sunday.
constexpr std::int64_t weekday_of_tab(std::size_t tab) {
    return static_cast<std::int64_t>((tab + 1) % screen::kDaysPerWeek);
}
constexpr screen::Weekday tab_of_weekday(std::int64_t weekday) {
    return static_cast<screen::Weekday>(positive_remainder(weekday - 1, kDaysPerWeek));
}

/// As it stands in the text, without the quotes; empty if it is missing or something else.
std::string_view member_of(const schedule::Entry& entry, std::string_view name, JsonValue::Type type) {
    const JsonValue member = find_member({.text = entry.written, .reading = JsonReading::AsTheOriginal}, name);
    return member.type == type ? member.raw : std::string_view();
}

}  // namespace

bool ScreenSchedule::has_changed() const {
    return read_at_ == nullptr || settings_.changed_since(Id::Schedule, read_revision_);
}

void ScreenSchedule::show(screen::View& view) {
    const std::string_view text = settings_.get<Id::Schedule>();
    // The text also moves when another setting gets a longer or shorter one.
    if (has_changed() || read_at_ != text.data()) {
        read(text);
    }
    view.schedule.is_readable = is_readable_;
    view.schedule.days = days_;
}

void ScreenSchedule::read(std::string_view text) {
    read_at_ = text.data();
    read_revision_ = settings_.revision();
    is_readable_ = text.empty() || settings::is_schedule(text);  // no text at all is an empty schedule
    const std::span days(days_);
    std::size_t end = 0;
    for (std::size_t day = 0; day < days.size(); ++day) {
        const std::size_t first = end;
        end = is_readable_ ? read_day(text, day, first) : first;
        days[day] = std::span(points_.rows).subspan(first, end - first);
    }
}

/// Returns the end of the rows of this day.
std::size_t ScreenSchedule::read_day(std::string_view text, std::size_t day, std::size_t first) {
    schedule::DayEntries entries(text, weekday_of_tab(day), schedule::ScheduleDeviations{});
    std::size_t end = first;
    for (std::uint16_t number = 0; end < SchedulePoints::kMost; ++number, ++end) {
        const std::optional<schedule::Entry> entry = entries.next();
        if (!entry.has_value()) {
            break;
        }
        insert_row(first, end, *entry, number);
    }
    return end;
}

/// Before the later ones, behind those of the same time. Usually that is the end.
void ScreenSchedule::insert_row(std::size_t first, std::size_t end, const schedule::Entry& entry,
                                std::uint16_t number) {
    const std::span rows(points_.rows);
    const std::span places(points_.places);
    std::size_t place = end;
    for (; place > first && places[place - 1].minute > entry.minute; --place) {
        rows[place] = rows[place - 1];
        places[place] = places[place - 1];
    }
    rows[place] = {
        .time = member_of(entry, "t", JsonValue::Type::Text),
        .temperature = member_of(entry, "v", JsonValue::Type::Number),
    };
    places[place] = {.minute = static_cast<std::int16_t>(entry.minute), .number = number};
}

void ScreenSchedule::show_next_point(screen::View& view) {
    using State = schedule::NextPoint::State;
    const schedule::NextPoint& next = plan_.next_point();
    screen::NextPointView& shown = view.system.next_point;
    if (next.state != State::Known) {
        shown.state = next.state == State::None ? screen::NextPointState::None : screen::NextPointState::Unknown;
        return;
    }
    const std::int64_t local_s = schedule::zone_of(settings_).local_from_unix(next.point.unix_s);
    next_time_ = schedule::clock_text(
        static_cast<std::int32_t>(positive_remainder(local_s, kSecondsPerDay) / kSecondsPerMinute));
    shown.state = screen::NextPointState::Known;
    shown.temperature_c = next.point.value_c;
    shown.day = tab_of_weekday(weekday_of(day_of(local_s)));
    shown.time = {next_time_.data(), next_time_.size()};
}

/// Not more than the flash storage takes, so that nothing longer comes into use (B22).
std::span<char> ScreenSchedule::room_for_text() {
    const std::span<char> buffer = settings_.text_buffer();
    return buffer.first(std::min(buffer.size(), Storage::kLongestText));
}

void ScreenSchedule::remove(screen::Weekday day, std::size_t index) {
    const auto tab = static_cast<std::size_t>(day);
    const std::span<const screen::SchedulePoint> rows = std::span(days_)[tab];
    if (has_changed() || index >= rows.size()) {
        ESP_LOGW(kTag, "the schedule has changed: no point was deleted");
        return;
    }
    const std::size_t row = static_cast<std::size_t>(rows.data() - points_.rows.data()) + index;
    const std::optional<std::size_t> length = schedule::without_entry(
        settings_.get<Id::Schedule>(), weekday_of_tab(tab), std::span(points_.places)[row].number, room_for_text(), {});
    if (length.has_value()) {
        settings_.take_text(Id::Schedule, *length);
    } else {
        ESP_LOGE(kTag, "the schedule cannot be written anew: no point was deleted");
    }
}

/// As the original: without a day, or if the stored text is no schedule, nothing happens, and nobody is told.
bool ScreenSchedule::add(const screen::NewSchedulePoint& point) {
    constexpr std::int32_t kMinutesPerHour = 60;
    constexpr float kTenthsPerDegree = 10.0F;
    const std::string_view text = settings_.get<Id::Schedule>();
    const bool is_schedule = text.empty() || settings::is_schedule(text);  // it can be newer than the last View
    if (!is_schedule || std::ranges::none_of(point.days, [](bool chosen) { return chosen; })) {
        return true;
    }
    schedule::NewEntry entry{
        .weekdays = {},
        .minute = (point.hour * kMinutesPerHour) + point.minute,
        .value_c = static_cast<float>(point.temperature_tenths_c) / kTenthsPerDegree,
    };
    for (std::size_t tab = 0; tab < point.days.size(); ++tab) {
        std::span(entry.weekdays)[static_cast<std::size_t>(weekday_of_tab(tab))] = std::span(point.days)[tab];
    }
    const std::optional<std::size_t> length = schedule::with_entry(text, entry, room_for_text(), {});
    if (!length.has_value()) {
        ESP_LOGW(kTag, "the schedule is full: no point was added");
        return false;
    }
    settings_.take_text(Id::Schedule, *length);
    return true;
}

}  // namespace ot3::app
