#include "stored_week.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <string_view>
#include <utility>

#include "json.h"

namespace ot3::screen_test {
namespace {

constexpr std::array<std::string_view, screen::kDaysPerWeek> kNames = {"mo", "tu", "we", "th", "fr", "sa", "su"};

std::string two_digits(int number) {
    return (number < 10 ? "0" : "") + std::to_string(number);
}

}  // namespace

StoredWeek::StoredWeek(std::string text) : text_(std::move(text)) {
    try {
        const Json week = Json::parse(text_);
        is_readable_ = week.is_object();
        for (std::size_t i = 0; i < days_.size(); ++i) {
            const Json* stored = is_readable_ ? week.find(kNames.at(i)) : nullptr;
            if (stored == nullptr) {
                continue;
            }
            days_.at(i).is_stored = true;
            for (const Json& point : stored->list()) {
                days_.at(i).points.push_back({.time = point["t"].text(), .temperature = point["v"].to_text()});
            }
        }
    } catch (const std::exception&) {
        is_readable_ = false;
    }
    update_shown();
}

screen::ScheduleView StoredWeek::view(bool is_on) const {
    screen::ScheduleView view{.is_on = is_on, .is_readable = is_readable_, .days = {}};
    for (std::size_t i = 0; i < days_.size(); ++i) {
        view.days.at(i) = days_.at(i).shown;
    }
    return view;
}

screen::NextPointView StoredWeek::next(const std::string& local_time) const {
    using std::chrono::day;
    using std::chrono::month;
    using std::chrono::year;
    const auto number = [&](std::size_t start, std::size_t length) {
        return std::stoi(local_time.substr(start, length));
    };
    const std::chrono::sys_days date =
        year(number(0, 4)) / month(static_cast<unsigned>(number(5, 2))) / day(static_cast<unsigned>(number(8, 2)));
    const std::size_t today = std::chrono::weekday(date).iso_encoding() - 1;
    const std::string now = local_time.substr(11, 5);
    // The last round is today again: what is over by now comes next week.
    for (std::size_t i = 0; i <= days_.size(); ++i) {
        const std::size_t day = (today + i) % days_.size();
        for (const Point& point : days_.at(day).points) {
            if (i > 0 || point.time > now) {
                return {.state = screen::NextPointState::Known,
                        .temperature_c = std::stof(point.temperature),
                        .day = static_cast<screen::Weekday>(day),
                        .time = point.time};
            }
        }
    }
    screen::NextPointView nothing;
    nothing.state = screen::NextPointState::None;
    return nothing;
}

void StoredWeek::add(const screen::NewSchedulePoint& point) {
    if (!is_readable_ || std::none_of(point.days.begin(), point.days.end(), [](bool chosen) { return chosen; })) {
        return;
    }
    const bool was_empty = std::none_of(days_.begin(), days_.end(), [](const Day& day) { return day.is_stored; });
    const Point added{.time = two_digits(point.hour) + ':' + two_digits(point.minute),
                      .temperature = Json(point.temperature_tenths_c / 10.0).to_text()};
    for (std::size_t i = 0; i < days_.size(); ++i) {
        Day& day = days_.at(i);
        day.is_stored = day.is_stored || was_empty || point.days.at(i);
        if (point.days.at(i)) {
            const auto later = std::find_if(day.points.begin(), day.points.end(),
                                            [&](const Point& other) { return other.time > added.time; });
            day.points.insert(later, added);
        }
    }
    write();
}

void StoredWeek::remove(screen::Weekday day, std::size_t index) {
    std::vector<Point>& points = days_.at(static_cast<std::size_t>(day)).points;
    points.erase(points.begin() + static_cast<std::ptrdiff_t>(index));
    write();
}

void StoredWeek::write() {
    text_ = "{";
    for (std::size_t i = 0; i < days_.size(); ++i) {
        if (!days_.at(i).is_stored) {
            continue;
        }
        text_ += (text_.size() > 1 ? ",\"" : "\"") + std::string(kNames.at(i)) + "\":[";
        for (const Point& point : days_.at(i).points) {
            text_ += (text_.ends_with('[') ? "" : ",");
            text_ += R"({"t":")" + point.time + R"(","v":)" + point.temperature + '}';
        }
        text_ += ']';
    }
    text_ += '}';
    update_shown();
}

void StoredWeek::update_shown() {
    for (Day& day : days_) {
        day.shown.clear();
        for (const Point& point : day.points) {
            day.shown.push_back({.time = point.time, .temperature = point.temperature});
        }
    }
}

}  // namespace ot3::screen_test
