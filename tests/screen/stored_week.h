#pragma once
#include <array>
#include <string>
#include <vector>

#include "ot3/screen/actions.h"
#include "ot3/screen/view.h"

namespace ot3::screen_test {

// The setting "schedule": the JSON text that the original stores, and changes to it as the original makes them
// (specs/05d-screen-design.md, sections 10 and 11).
class StoredWeek {
public:
    // Any text; one that is no schedule stays as it is.
    explicit StoredWeek(std::string text);

    [[nodiscard]] const std::string& text() const { return text_; }
    // Valid until the week changes.
    [[nodiscard]] screen::ScheduleView view(bool is_on) const;
    // The first point after `local_time` ("2026-01-14 18:24:00"), also over the end of the week.
    [[nodiscard]] screen::NextPointView next(const std::string& local_time) const;
    void add(const screen::NewSchedulePoint& point);
    void remove(screen::Weekday day, std::size_t index);

private:
    struct Point {
        std::string time;
        std::string temperature;
    };
    struct Day {
        bool is_stored = false;
        std::vector<Point> points;
        std::vector<screen::SchedulePoint> shown;
    };
    void write();
    void update_shown();

    std::string text_;
    bool is_readable_ = false;
    std::array<Day, screen::kDaysPerWeek> days_;
};

}  // namespace ot3::screen_test
