#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

#include "panel.h"

// Rules of the schedule page and its form that no state of specs/vectors/05d-pages.json shows.
namespace {

using ot3::screen::kDaysPerWeek;
using ot3::screen::NewSchedulePoint;
using ot3::screen::SchedulePoint;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::kPassMs;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

using Texts = std::vector<std::string>;

constexpr lv_point_t kScheduleTile{350, 366};
constexpr lv_point_t kSwitch{320, 74};
constexpr lv_point_t kTuesday{112, 130};
constexpr lv_point_t kSunday{430, 130};
constexpr lv_point_t kFirstDelete{416, 184};
constexpr lv_point_t kSecondDelete{416, 238};
constexpr lv_point_t kAddPoint{240, 437};
// In the form.
constexpr lv_point_t kThursdayBox{230, 118};
constexpr lv_point_t kSundayBox{427, 118};
constexpr lv_point_t kHour{306, 267};
constexpr lv_point_t kMinute{415, 267};
constexpr lv_point_t kRing16Degrees{143, 172};
constexpr lv_point_t kAdd{131, 430};
constexpr lv_point_t kCancel{349, 430};
constexpr std::uint32_t kLongPressMs = 1500;

const std::string kFormTemperature = "5.0\u00b0C";
const std::vector<SchedulePoint> kTwoPoints = {{.time = "06:00", .temperature = "21.5"},
                                               {.time = "22:30", .temperature = "16"}};

void open_schedule(Panel& panel) {
    panel.tap(kMenuButton);
    panel.tap(kScheduleTile);
    REQUIRE(panel.shows("Schedule"));
}

// Texts of the rows, all days one after the other.
Texts rows(const Panel& panel) {
    const Texts all = panel.texts();
    Texts found;
    std::copy_if(all.begin(), all.end(), std::back_inserter(found), [](const std::string& text) {
        return text.find(" \u00b0C") != std::string::npos || (text.size() == 5 && text.at(2) == ':');
    });
    return found;
}

std::array<bool, kDaysPerWeek> only(std::size_t day) {
    std::array<bool, kDaysPerWeek> days{};
    days.at(day) = true;
    return days;
}

// From one place to another in steps of one pass.
void drag(Panel& panel, lv_point_t from, lv_point_t to) {
    constexpr int kSteps = 10;
    for (int i = 0; i <= kSteps; ++i) {
        panel.press({static_cast<lv_coord_t>(from.x + ((to.x - from.x) * i / kSteps)),
                     static_cast<lv_coord_t>(from.y + ((to.y - from.y) * i / kSteps))},
                    kPassMs);
    }
    panel.lift();
    panel.wait();
}

TEST_CASE("the switch turns the schedule on and off and follows the setting") {
    Panel panel(normal_view());
    open_schedule(panel);
    panel.tap(kSwitch);
    CHECK(panel.app.view.schedule.is_on);
    panel.tap(kSwitch);
    CHECK_FALSE(panel.app.view.schedule.is_on);
    panel.app.view.schedule.is_on = true;
    panel.wait();
    panel.tap(kSwitch);
    CHECK_FALSE(panel.app.view.schedule.is_on);
    CHECK(panel.app.stores == 3);
}

TEST_CASE("rows follow the schedule") {
    Panel panel(normal_view());
    open_schedule(panel);
    CHECK(rows(panel).empty());
    panel.app.points.at(0) = kTwoPoints;
    panel.app.show_points();
    panel.wait();
    CHECK(rows(panel) == Texts{"06:00", "21.5 \u00b0C", "22:30", "16 \u00b0C"});
    SUBCASE("only the temperature differs") {
        panel.app.points.at(0).at(1).temperature = "17.5";
        panel.wait();
        CHECK(rows(panel) == Texts{"06:00", "21.5 \u00b0C", "22:30", "17.5 \u00b0C"});
    }
    SUBCASE("only the time differs") {
        panel.app.points.at(0).at(0).time = "05:00";
        panel.wait();
        CHECK(rows(panel) == Texts{"05:00", "21.5 \u00b0C", "22:30", "16 \u00b0C"});
    }
    SUBCASE("other day") {
        panel.app.points.at(6) = {kTwoPoints.front()};
        panel.app.points.at(0).pop_back();
        panel.app.show_points();
        panel.wait();
        CHECK(rows(panel) == Texts{"06:00", "21.5 \u00b0C", "06:00", "21.5 \u00b0C"});
    }
    CHECK(panel.app.stores == 0);
}

TEST_CASE("the example row stays while the stored text is no schedule, and its button does nothing") {
    Panel panel(normal_view());
    panel.app.view.schedule.is_readable = false;
    open_schedule(panel);
    CHECK(rows(panel) == Texts{"23:44", "23.5 \u00b0C"});
    panel.tap(kFirstDelete);
    CHECK(panel.app.stores == 0);
    CHECK(rows(panel) == Texts{"23:44", "23.5 \u00b0C"});
    panel.app.view.schedule.is_readable = true;
    panel.wait();
    CHECK(rows(panel).empty());
}

TEST_CASE("a delete button removes the point of its row and day") {
    Panel panel(normal_view());
    panel.app.points.at(0) = kTwoPoints;
    panel.app.points.at(1) = kTwoPoints;
    panel.app.show_points();
    open_schedule(panel);
    panel.tap(kTuesday);
    panel.tap(kSecondDelete);
    CHECK(panel.app.points.at(0).size() == 2);
    REQUIRE(panel.app.points.at(1).size() == 1);
    CHECK(panel.app.points.at(1).front().time == "06:00");
    CHECK(panel.app.stores == 1);
    panel.tap(kFirstDelete);
    CHECK(panel.app.points.at(1).empty());
    panel.tap(kFirstDelete);
    CHECK(panel.app.stores == 2);
}

TEST_CASE("a delete button acts when the finger is lifted, and not if the finger scrolls the list") {
    Panel panel(normal_view());
    panel.app.points.at(0) = std::vector<SchedulePoint>(10, kTwoPoints.front());
    panel.app.show_points();
    open_schedule(panel);
    drag(panel, kSecondDelete, {kSecondDelete.x, static_cast<lv_coord_t>(kSecondDelete.y - 50)});
    CHECK(panel.app.stores == 0);
    panel.press(kSecondDelete, kLongPressMs);
    CHECK(panel.app.stores == 0);
    panel.lift();
    CHECK(panel.app.stores == 1);
}

TEST_CASE("rows that did not change are not drawn again") {
    Panel panel(normal_view());
    panel.app.points.at(0) = kTwoPoints;
    panel.app.show_points();
    open_schedule(panel);
    panel.wait();
    const int before = panel.drawn_areas();
    panel.wait();
    CHECK(panel.drawn_areas() == before);
}

TEST_CASE("the page opens with the day shown last") {
    Panel panel(normal_view());
    open_schedule(panel);
    panel.tap(kSunday);
    panel.tap(kMenuButton);
    panel.tap(kScheduleTile);
    panel.tap(kAddPoint);
    CHECK(panel.ticked() == Texts{"Su"});
}

// Measured in the original.
TEST_CASE("a list that was scrolled is at its top when the page opens again") {
    const std::vector<SchedulePoint> many(10, {.time = "06:00", .temperature = "21.5"});
    Panel panel(normal_view());
    panel.app.view.schedule.days.front() = many;
    open_schedule(panel);
    const auto is_at_top = [&, top = panel.pixels()] {
        return std::equal(top.begin(), top.end(), panel.pixels().begin(),
                          [](lv_color_t one, lv_color_t other) { return one.full == other.full; });
    };
    drag(panel, {200, 350}, {200, 200});
    CHECK_FALSE(is_at_top());
    panel.tap(kMenuButton);
    panel.tap(kScheduleTile);
    CHECK(is_at_top());
}

TEST_CASE("a swipe over the rows changes the day") {
    Panel panel(normal_view());
    open_schedule(panel);
    drag(panel, {400, 300}, {100, 300});
    panel.tap(kAddPoint);
    CHECK(panel.ticked() == Texts{"Tu"});
}

TEST_CASE("the form hides the menu button and gives it back") {
    Panel panel(normal_view());
    open_schedule(panel);
    for (const lv_point_t end : {kCancel, kAdd}) {
        panel.tap(kAddPoint);
        REQUIRE(panel.shows(kFormTemperature));
        panel.tap(kMenuButton);
        CHECK(panel.shows(kFormTemperature));
        panel.tap(end);
        CHECK_FALSE(panel.shows(kFormTemperature));
    }
    panel.tap(kMenuButton);
    CHECK(panel.shows("Central Heating"));
}

TEST_CASE("B178: a point without a time or a number shows that, and is deleted like the others") {
    const std::vector<SchedulePoint> points = {{.time = "06:00", .temperature = ""},
                                               {.time = "", .temperature = "16"},
                                               {.time = "25:00", .temperature = "18"}};
    SUBCASE("corrected") {
        Panel panel(normal_view());
        panel.app.points.at(0) = points;
        panel.app.show_points();
        open_schedule(panel);
        CHECK(rows(panel) == Texts{"06:00", "-- \u00b0C", "--:--", "16 \u00b0C", "25:00", "18 \u00b0C"});
        panel.tap(kSecondDelete);
        CHECK(rows(panel) == Texts{"06:00", "-- \u00b0C", "25:00", "18 \u00b0C"});
    }
    SUBCASE("in the original") {
        Panel panel(normal_view(), ot3::screen::kAsTheOriginal);
        panel.app.points.at(0) = points;
        panel.app.show_points();
        open_schedule(panel);
        CHECK(panel.shows("Text"));
        CHECK(rows(panel) == Texts{"06:00", "null \u00b0C", "16 \u00b0C", "25:00", "18 \u00b0C"});
    }
}

TEST_CASE("Add acts once, when the finger is lifted") {
    Panel panel(normal_view());
    open_schedule(panel);
    panel.tap(kAddPoint);
    panel.press(kAdd, kLongPressMs);
    CHECK(panel.app.new_points.empty());
    panel.lift();
    CHECK(panel.app.new_points.size() == 1);
}

// B22: not in the original, which takes the point and loses the schedule at the next start.
TEST_CASE("a point for which there is no room: the form stays and says so") {
    const std::string refused = "Schedule full, nothing added";
    const std::string title = "Add set point";
    Panel panel(normal_view());
    open_schedule(panel);
    panel.tap(kAddPoint);
    CHECK(panel.titles() == Texts{title});
    panel.app.is_schedule_full = true;
    panel.tap(kThursdayBox);
    panel.tap(kAdd);
    CHECK(panel.shows(kFormTemperature));
    CHECK(panel.titles() == Texts{refused});
    CHECK(panel.ticked() == Texts{"Mo", "Th"});
    SUBCASE("left with Cancel, the next time without the message") {
        panel.tap(kCancel);
        CHECK_FALSE(panel.shows(kFormTemperature));
        panel.tap(kAddPoint);
        CHECK(panel.titles() == Texts{title});
        CHECK(panel.app.stores == 0);
    }
    SUBCASE("there is room again") {
        panel.app.is_schedule_full = false;
        panel.tap(kAdd);
        CHECK_FALSE(panel.shows(kFormTemperature));
        REQUIRE(panel.app.new_points.size() == 1);
        CHECK(panel.app.new_points.front().days.at(3));
    }
}

TEST_CASE("the form gives day, time and temperature and keeps the last two for the next use") {
    Panel panel(normal_view());
    open_schedule(panel);
    panel.tap(kAddPoint);
    panel.hold(kRing16Degrees, ot3::screen_test::kTurnMs);
    // One line is 40 px high.
    drag(panel, kHour, {kHour.x, static_cast<lv_coord_t>(kHour.y - 80)});
    drag(panel, kMinute, {kMinute.x, static_cast<lv_coord_t>(kMinute.y - 40)});
    CHECK(panel.app.new_points.empty());
    panel.tap(kThursdayBox);
    panel.tap(kSundayBox);
    const int chosen_tenths_c = panel.rings().front();
    REQUIRE(chosen_tenths_c % 10 != 0);
    panel.tap(kAdd);
    REQUIRE(panel.app.new_points.size() == 1);
    const NewSchedulePoint first = panel.app.new_points.front();
    std::array<bool, kDaysPerWeek> days = only(0);
    days.at(3) = true;
    days.at(6) = true;
    CHECK(first.days == days);
    CHECK(first.temperature_tenths_c == chosen_tenths_c);
    CHECK(first.hour > 0);
    CHECK(first.minute > 0);
    CHECK(first.hour != first.minute);

    panel.tap(kTuesday);
    panel.tap(kAddPoint);
    panel.tap(kCancel);
    CHECK(panel.app.new_points.size() == 1);
    panel.tap(kAddPoint);
    CHECK(panel.ticked() == Texts{"Tu"});
    panel.tap(kAdd);
    REQUIRE(panel.app.new_points.size() == 2);
    const NewSchedulePoint& second = panel.app.new_points.back();
    CHECK(second.days == only(1));
    CHECK(second.temperature_tenths_c == first.temperature_tenths_c);
    CHECK(second.hour == first.hour);
    CHECK(second.minute == first.minute);
}

}  // namespace
