// The weekly schedule between the settings and the pages: what they get to show, and what the user changes there.
#include "screen_schedule.h"

#include <doctest/doctest.h>

#include <array>
#include <ctime>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ot3/screen/system_info.h"
#include "settings_part.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::app::SchedulePoints;
using ot3::app::ScreenSchedule;
using ot3::schedule::HoldMode;
using ot3::settings::Id;
using ot3::settings::Settings;
namespace screen = ot3::screen;
using screen::Weekday;

constexpr std::int64_t kMondayS = 1767571200;  // 2026-01-05 00:00 UTC
constexpr std::int64_t kHour = 3600;
constexpr std::size_t kLongest = ot3::Storage::kLongestText;

struct Rig {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel{trace};
    ot3::sim::Board board{kernel};
    Settings settings;
    ot3::app::SettingsPart part{settings, {}};
    ot3::app::PlanPart plan{settings, part.places(), {}};
    std::unique_ptr<SchedulePoints> points = std::make_unique<SchedulePoints>();
    ScreenSchedule schedule{settings, plan, *points};
    screen::View view;

    explicit Rig(std::string_view text = "{}") {
        store(text);
        REQUIRE(settings.set(Id::Tz, "UTC0"));
        settings.set<Id::ScheduleEn>(true);
        settings.set<Id::OptStart>(false);
        settings.set<Id::RoomSp>(20.0F);
        plan.start();
        show();
    }
    void store(std::string_view text) { REQUIRE(settings.set(Id::Schedule, text)); }
    [[nodiscard]] std::string stored() const { return std::string(settings.get<Id::Schedule>()); }
    void show() {
        view = {};
        view.schedule.is_on = settings.get<Id::ScheduleEn>();
        schedule.show(view);
        schedule.show_next_point(view);
    }
    /// The rows of a day, "06:00 21.5|22:30 16".
    [[nodiscard]] std::string rows(Weekday day) const {
        std::string all;
        for (const screen::SchedulePoint& point : view.schedule.days.at(static_cast<std::size_t>(day))) {
            all += (all.empty() ? "" : "|") + std::string(point.time) + ' ' + std::string(point.temperature);
        }
        return all;
    }
    /// Passes of the main loop every second.
    void run(std::int64_t from_s, std::int64_t seconds) {
        for (std::int64_t second = 0; second < seconds; ++second) {
            uptime_ms += 1'000;
            plan.pass({.now_ms = uptime_ms,
                       .unix_s = from_s + second,
                       .room_c = 20.0F,
                       .room_known = true,
                       .on_fallback = false,
                       .is_corrected = false,
                       .outside_c = 5.0F});
        }
        show();
    }
    /// The last line of the info page.
    [[nodiscard]] std::string next_line() const {
        const std::string text(screen::system_info(view, {}).view());
        return text.substr(text.rfind('\n') + 1);
    }
    std::uint32_t uptime_ms = 0;
};

screen::NewSchedulePoint point_on(std::initializer_list<Weekday> days, int hour, int minute, int tenths_c) {
    screen::NewSchedulePoint point{.days = {},
                                   .hour = static_cast<std::uint8_t>(hour),
                                   .minute = static_cast<std::uint8_t>(minute),
                                   .temperature_tenths_c = static_cast<std::int16_t>(tenths_c)};
    for (const Weekday day : days) {
        point.days.at(static_cast<std::size_t>(day)) = true;
    }
    return point;
}

/// A point so many hours ahead, in UTC. The clock is that of this computer, because the next point is worked out for
/// the clock of the unit.
struct Ahead {
    explicit Ahead(int hours) {
        const std::time_t at_s = std::time(nullptr) + (hours * kHour);
        REQUIRE(gmtime_r(&at_s, &at) != nullptr);
        tab = static_cast<Weekday>((at.tm_wday + 6) % 7);  // the tabs begin with Monday
        std::array<char, 16> text{};
        REQUIRE(std::strftime(text.data(), text.size(), "%a, %H:%M", &at) != 0);
        shown = text.data();
        time = shown.substr(shown.size() - 5);
        constexpr std::array kKeys{"su", "mo", "tu", "we", "th", "fr", "sa"};
        key = kKeys.at(static_cast<std::size_t>(at.tm_wday));
    }
    /// A schedule with only this point.
    [[nodiscard]] std::string schedule(const std::string& value) const {
        return "{\"" + key + R"(":[{"t":")" + time + R"(","v":)" + value + "}]}";
    }
    std::tm at{};
    Weekday tab{};
    std::string time;   ///< "06:30"
    std::string shown;  ///< as on the info page, "Mon, 06:30"
    std::string key;    ///< of its day in the schedule
};

/// So many entries of the shortest form on a Monday.
std::string shortest(std::size_t count) {
    std::string text = "{mo:[";
    for (std::size_t i = 0; i < count; ++i) {
        text += "{t:'0:0',v:5},";
    }
    text.back() = ']';
    return text + '}';
}

}  // namespace

TEST_CASE("every day shows its own points, as they are stored") {
    const Rig rig(R"({"su":[{"t":"9:5","v":19.50}],"mo":[{"t":"06:00","v":21.5},{"t":"22:30","v":16}],
                      "sa":[{"t":"10:00","v":45}]})");
    CHECK(rig.view.schedule.is_readable);
    CHECK(rig.rows(Weekday::Monday) == "06:00 21.5|22:30 16");
    CHECK(rig.rows(Weekday::Tuesday).empty());
    CHECK(rig.rows(Weekday::Saturday) == "10:00 45");
    CHECK(rig.rows(Weekday::Sunday) == "9:5 19.50");
}

TEST_CASE("the rows of a day stand in the order of time, those of the same time in that of the text") {
    const Rig rig(R"({"mo":[{"t":"22:00","v":1},{"t":"06:00","v":2},{"t":"9:00","v":3},{"t":"06:00","v":4}]})");
    CHECK(rig.rows(Weekday::Monday) == "06:00 2|06:00 4|9:00 3|22:00 1");
}

TEST_CASE("no text is an empty schedule; what is no schedule keeps the rows, and nothing can be changed") {
    Rig rig("");
    CHECK(rig.view.schedule.is_readable);
    CHECK(rig.rows(Weekday::Monday).empty());
    CHECK(rig.schedule.add(point_on({Weekday::Monday}, 6, 0, 210)));
    rig.show();
    CHECK(rig.rows(Weekday::Monday) == "06:00 21");
    for (const char* text : {"nonsense", "[1]", R"({"mo":[{"t":"06:00","v":21}])"}) {
        rig.store(text);
        rig.show();
        CHECK_FALSE(rig.view.schedule.is_readable);
        rig.schedule.remove(Weekday::Monday, 0);
        CHECK(rig.schedule.add(point_on({Weekday::Monday}, 6, 0, 210)));  // as the original: the form closes
        CHECK(rig.stored() == text);
    }
}

// Decision 69: as the original, the page shows everything that stands in the list, so that it can be deleted.
TEST_CASE("points that never act are shown and can be deleted; those without a usable time stand last") {
    const char* text = R"({"mo":[{"v":17},{"t":"25:00","v":1},{"t":"07:00"},{"t":"06:00","v":"21"},"{t:'1:00',v:1}",)"
                       R"([1],{"t":7,"v":2},{"t":"05:00","v":18}]})";
    Rig rig(text);
    const std::vector<std::string> rows = {"05:00 18", "06:00 ", "07:00 ", " 17", "25:00 1", " 2"};
    for (std::size_t deleted = 0; deleted <= rows.size(); ++deleted) {  // the last time none
        CAPTURE(deleted);
        rig.store(text);
        rig.show();
        rig.schedule.remove(Weekday::Monday, deleted);
        rig.show();
        std::string left;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            left += i == deleted ? "" : (left.empty() ? "" : "|") + rows[i];
        }
        CHECK(rig.rows(Weekday::Monday) == left);
        CHECK(rig.stored().find(R"("{t:'1:00',v:1}",[1])") != std::string::npos);
    }
    rig.schedule.remove(Weekday::Monday, 4);
    CHECK(rig.stored() == R"({"mo":[{"v":17},{"t":"07:00"},{"t":"06:00","v":"21"},"{t:'1:00',v:1}",[1],)"
                          R"({"t":7,"v":2},{"t":"05:00","v":18}]})");
    rig.show();  // of all these only one can come next
    CHECK(rig.next_line() == "Setpoint: 18.0\u00b0 on Mon, 05:00");
}

// B180: the original deletes the first point with that time.
TEST_CASE("exactly the point of the row goes, also among several of the same time and in a text without order") {
    const char* text = R"({"tu":[{"t":"22:00","v":16},{"t":"06:00","v":20},{"t":"06:00","v":21},{"t":"06:00","v":22}],)"
                       R"("we":[{"t":"06:00","v":23}]})";
    Rig rig(text);
    REQUIRE(rig.rows(Weekday::Tuesday) == "06:00 20|06:00 21|06:00 22|22:00 16");
    const char* const left[] = {"06:00 21|06:00 22|22:00 16", "06:00 20|06:00 22|22:00 16",
                                "06:00 20|06:00 21|22:00 16", "06:00 20|06:00 21|06:00 22"};
    for (std::size_t i = 0; i < 4; ++i) {
        rig.store(text);
        rig.show();
        rig.schedule.remove(Weekday::Tuesday, i);
        rig.show();
        CHECK(rig.rows(Weekday::Tuesday) == left[i]);
        CHECK(rig.rows(Weekday::Wednesday) == "06:00 23");
    }
}

TEST_CASE("a new point is in the next view on every chosen day, also if there is one with that time") {
    Rig rig;
    const auto point = point_on({Weekday::Monday, Weekday::Sunday}, 6, 5, 203);
    CHECK(rig.schedule.add(point));
    CHECK(rig.stored() ==
          R"({"mo":[{"t":"06:05","v":20.3}],"tu":[],"we":[],"th":[],"fr":[],"sa":[],"su":[{"t":"06:05","v":20.3}]})");
    CHECK(rig.schedule.add(point));
    rig.show();
    CHECK(rig.rows(Weekday::Monday) == "06:05 20.3|06:05 20.3");
    CHECK(rig.rows(Weekday::Sunday) == "06:05 20.3|06:05 20.3");
    CHECK(rig.rows(Weekday::Saturday).empty());
    CHECK(rig.settings.unsaved()[ot3::settings::index_of(Id::Schedule)]);
}

TEST_CASE("without a day nothing is stored") {
    Rig rig;
    const std::uint32_t revision = rig.settings.revision();
    CHECK(rig.schedule.add(point_on({}, 6, 0, 210)));
    CHECK(rig.settings.revision() == revision);
    CHECK(rig.stored() == "{}");
}

TEST_CASE("the schedule changed after the last view: no point is deleted, whichever stands there now") {
    Rig rig(R"({"mo":[{"t":"06:00","v":21},{"t":"08:00","v":18}]})");
    const std::string from_the_web = R"({"mo":[{"t":"08:00","v":18},{"t":"22:00","v":16}]})";
    rig.store(from_the_web);
    rig.schedule.remove(Weekday::Monday, 0);
    CHECK(rig.stored() == from_the_web);
    rig.show();
    rig.schedule.remove(Weekday::Monday, 2);  // there is no such row
    CHECK(rig.stored() == from_the_web);
    rig.schedule.remove(Weekday::Monday, 0);
    CHECK(rig.stored() == R"({"mo":[{"t":"22:00","v":16}]})");
    rig.schedule.remove(Weekday::Monday, 0);  // not before the next view
    CHECK(rig.stored() == R"({"mo":[{"t":"22:00","v":16}]})");
}

TEST_CASE("the points stay right when another setting moves the text, and are not read again without need") {
    Rig rig(R"({"mo":[{"t":"06:00","v":21},{"t":"08:00","v":18}]})");
    const auto* const before = rig.view.schedule.days.front().front().time.data();
    rig.settings.set<Id::ChMin>(37.0F);
    rig.points->rows.front().temperature = "not read again";
    rig.show();
    CHECK(rig.rows(Weekday::Monday) == "06:00 not read again|08:00 18");
    // Texts that stand before and behind that of the schedule in memory.
    for (const auto& row : ot3::settings::kTable) {
        if (ot3::settings::type_of(row.id) == ot3::settings::Type::Text && row.id != Id::Schedule) {
            REQUIRE(rig.settings.set(row.id, "a longer text than it was before"));
            rig.show();
            CHECK(rig.rows(Weekday::Monday) == "06:00 21|08:00 18");
        }
    }
    CHECK(rig.view.schedule.days.front().front().time.data() != before);
    rig.schedule.remove(Weekday::Monday, 0);
    CHECK(rig.stored() == R"({"mo":[{"t":"08:00","v":18}]})");
}

TEST_CASE("every schedule that can be stored is shown whole") {
    const std::string longest = shortest(SchedulePoints::kMost);
    CHECK(longest.size() <= kLongest);
    CHECK(shortest(SchedulePoints::kMost + 1).size() > kLongest);
    const Rig rig(longest);
    CHECK(rig.view.schedule.days.front().size() == SchedulePoints::kMost);
    CHECK(rig.view.schedule.days.front().back().temperature == "5");
}

TEST_CASE("B22: a point that would make the schedule too long is refused, and the old one stays") {
    Rig rig;
    const auto point = point_on({Weekday::Monday, Weekday::Friday}, 23, 59, 215);
    std::size_t added = 0;
    while (rig.schedule.add(point)) {
        ++added;
        REQUIRE(added < 200);
    }
    const std::string full = rig.stored();
    CHECK(added == 85);  // 57 characters for 7 empty days, 46 for each point on two days, 2 commas less
    CHECK(full.size() <= kLongest);
    CHECK(full.size() + (2 * 23) > kLongest);
    rig.show();
    CHECK(rig.view.schedule.days.at(0).size() == added);
    CHECK(rig.view.schedule.days.at(4).size() == added);
    // One day less fits, or the same after a point has gone.
    rig.schedule.remove(Weekday::Monday, 0);
    CHECK(rig.schedule.add(point_on({Weekday::Sunday}, 6, 0, 210)));
}

// As a schedule from the web page: the plan looks every 20 s (specs/03b, 4.2).
TEST_CASE("a point from the screen acts at the next check, and with the schedule off not at all") {
    Rig rig;
    rig.run(kMondayS + (12 * kHour), 60);
    CHECK(rig.settings.get<Id::RoomSp>() == 20.0F);
    SUBCASE("on") {
        CHECK(rig.schedule.add(point_on({Weekday::Monday}, 8, 0, 235)));
        rig.run(kMondayS + (12 * kHour) + 60, 20);
        CHECK(rig.settings.get<Id::RoomSp>() == 23.5F);
        CHECK(rig.schedule.add(point_on({Weekday::Monday}, 9, 0, 180)));
        rig.run(kMondayS + (12 * kHour) + 80, 20);
        CHECK(rig.settings.get<Id::RoomSp>() == 18.0F);
        rig.schedule.remove(Weekday::Monday, 1);
        rig.run(kMondayS + (12 * kHour) + 100, 20);
        CHECK(rig.settings.get<Id::RoomSp>() == 23.5F);
    }
    SUBCASE("off: stored, shown and used once it is switched on") {
        rig.settings.set<Id::ScheduleEn>(false);
        CHECK(rig.schedule.add(point_on({Weekday::Monday}, 8, 0, 235)));
        rig.run(kMondayS + (12 * kHour) + 60, 60);
        CHECK(rig.settings.get<Id::RoomSp>() == 20.0F);
        CHECK(rig.rows(Weekday::Monday) == "08:00 23.5");
        CHECK(rig.next_line() == "Schedule: Disabled");
        rig.settings.set<Id::ScheduleEn>(true);
        rig.run(kMondayS + (12 * kHour) + 120, 20);
        CHECK(rig.settings.get<Id::RoomSp>() == 23.5F);
    }
}

// Expected: the table in docs/design-decisions.md, 70. The passing of time and a clock that was not set are tested in
// tests/unit/next_point_test.cpp.
TEST_CASE("the info page: the next point is there at once") {
    const Ahead first(5);
    const Ahead second(9);
    Rig rig(first.schedule("21.5"));
    CHECK(rig.next_line() == "Setpoint: 21.5\u00b0 on " + first.shown);  // before the first pass of the plan
    SUBCASE("a new text") {
        rig.store(second.schedule("16"));
        rig.show();
        CHECK(rig.next_line() == "Setpoint: 16.0\u00b0 on " + second.shown);
    }
    SUBCASE("a new point from the screen") {
        const Ahead sooner(2);
        CHECK(rig.schedule.add(point_on({sooner.tab}, sooner.at.tm_hour, sooner.at.tm_min, 195)));
        rig.show();
        CHECK(rig.next_line() == "Setpoint: 19.5\u00b0 on " + sooner.shown);
    }
    SUBCASE("a hold") {
        CHECK(rig.plan.request({.mode = HoldMode::Boost, .temperature_c = 23.0F, .minutes = 60}) ==
              ot3::settings::Refusal::None);
        rig.run(std::time(nullptr), 30);
        CHECK(rig.settings.get<Id::RoomSp>() == 23.0F);
        CHECK(rig.next_line() == "Setpoint: 21.5\u00b0 on " + first.shown);
    }
    SUBCASE("above and below the limits of the room setpoint: as it will be applied") {
        rig.settings.set<Id::RoomSpMax>(20);
        rig.show();
        CHECK(rig.next_line() == "Setpoint: 20.0\u00b0 on " + first.shown);
        rig.settings.set<Id::RoomSpMax>(30);
        rig.settings.set<Id::RoomSpMin>(22);
        rig.show();
        CHECK(rig.next_line() == "Setpoint: 22.0\u00b0 on " + first.shown);
    }
    SUBCASE("day and time are those of the schedule in every zone") {
        for (const char* zone : {"<+0530>-5:30", "<-11>11", "<+14>-14"}) {
            REQUIRE(rig.settings.set(Id::Tz, zone));
            rig.show();
            CHECK(rig.next_line() == "Setpoint: 21.5\u00b0 on " + first.shown);
        }
    }
}

TEST_CASE("the info page: when no point comes next") {
    const Ahead point(5);
    Rig rig(point.schedule("21.5"));
    SUBCASE("in the mode cool none acts") {
        REQUIRE(rig.settings.set(Id::ChMode, "cool"));
        rig.show();
        CHECK(rig.next_line() == "Setpoint: Undefined");
    }
    SUBCASE("the schedule has none that can be used") {
        rig.store(R"({"mo":[{"t":"25:00","v":21}]})");
        rig.show();
        CHECK(rig.next_line() == "Setpoint: Not Set");
    }
    SUBCASE("switched off") {
        rig.settings.set<Id::ScheduleEn>(false);
        rig.show();
        CHECK(rig.next_line() == "Schedule: Disabled");
    }
    SUBCASE("at the start of the display the plan is not touched: another task may be starting it") {
        rig.view = {};
        rig.schedule.show(rig.view);
        CHECK(rig.rows(point.tab) == point.time + " 21.5");
        CHECK(rig.view.system.next_point.state == screen::NextPointState::Unknown);
    }
}
