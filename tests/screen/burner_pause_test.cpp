#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ot3/screen/status_line.h"
#include "panel.h"

// What the heating page says while the burner protection holds heating back. Texts, place and limits:
// docs/features/F05-burner-protection.md, "Screen of the thermostat".
namespace {

using ot3::screen::heating_status;
using ot3::screen::HeatingMode;
using ot3::screen::PauseView;
using ot3::screen::StatusLine;
using ot3::screen::View;
using ot3::screen_test::heating_view;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

constexpr PauseView kNoPause{};

PauseView rest(std::uint16_t minutes_left, std::uint16_t last_burn_min) {
    return {.phase = "resting", .reason = "last burn", .minutes_left = minutes_left, .last_burn_min = last_burn_min};
}
PauseView wait(std::uint16_t minutes_left) {
    return {.phase = "waiting", .reason = "low demand", .minutes_left = minutes_left, .last_burn_min = {}};
}

struct Row {
    PauseView pause;
    const char* status;
    const char* reason;
};

View paused_view(const PauseView& pause) {
    View view = normal_view();
    view.pause = pause;
    return view;
}

// How many of the pixels in `picture` that are not black look different now.
std::size_t covered_pixels(const std::vector<lv_color_t>& picture, const std::vector<lv_color_t>& now) {
    std::size_t covered = 0;
    for (std::size_t i = 0; i < picture.size(); ++i) {
        covered += picture[i].full != 0 && picture[i].full != now[i].full ? 1U : 0U;
    }
    return covered;
}

bool is_same(const std::vector<lv_color_t>& one, const std::vector<lv_color_t>& other) {
    return std::equal(one.begin(), one.end(), other.begin(), other.end(),
                      [](lv_color_t a, lv_color_t b) { return a.full == b.full; });
}

void check_lines(const View& view, std::string_view status, std::string_view reason) {
    const StatusLine line = heating_status(view);
    CHECK(line.text.view() == status);
    CHECK(line.is_pause == !reason.empty());
    if (line.is_pause) {
        CHECK(ot3::screen::pause_reason(view.pause).view() == reason);
    }
}

TEST_CASE("a pause is told with its longest time left and its reason") {
    const std::vector<Row> rows = {
        {kNoPause, "idle", ""},
        {rest(51, 6), "resting, at most 51 min", "burner protection: last burn 6 min"},
        {rest(60, 0), "resting, at most 60 min", "burner protection: last burn < 1 min"},
        {rest(10, 99), "resting, at most 10 min", "burner protection: last burn 99 min"},
        {rest(10, 100), "resting, at most 10 min", "burner protection"},
        {rest(10, 65535), "resting, at most 10 min", "burner protection"},
        {wait(35), "waiting, at most 35 min", "burner protection: low demand"},
        {wait(1), "waiting, at most 1 min", "burner protection: low demand"},
        // What the unit does not know is left out.
        {{.phase = "resting", .reason = "", .minutes_left = {}, .last_burn_min = {}}, "resting", "burner protection"},
    };
    for (const Row& row : rows) {
        check_lines(paused_view(row.pause), row.status, row.reason);
        CHECK_FALSE(heating_status(paused_view(row.pause)).is_error);
    }
}

TEST_CASE("errors and a heating boiler go before a pause, and only mode heat has one") {
    View view = paused_view(rest(51, 6));
    view.boiler.activity = "heating";
    check_lines(view, "heating", "");
    view = paused_view(rest(51, 6));
    view.system.trouble = "Sensor error";
    check_lines(view, "Sensor error", "");
    for (const HeatingMode mode : {HeatingMode::Cool, HeatingMode::Manual, HeatingMode::Off}) {
        view = paused_view(rest(51, 6));
        view.heating.mode = mode;
        check_lines(view, "idle", "");
    }
}

TEST_CASE("the small line comes with the first pause and goes with it") {
    Panel page(normal_view());
    page.wait();
    const auto before = page.pixels();
    const std::size_t labels = page.texts().size();
    for (const PauseView& pause : {rest(51, 6), wait(35)}) {
        page.app.view.pause = pause;
        page.wait();
        CHECK(page.texts().size() == labels + 1);
        CHECK(page.shows(std::string(ot3::screen::pause_reason(pause).view())));
        page.app.view.pause = kNoPause;
        page.wait();
        CHECK(page.texts().size() == labels);
        CHECK(page.shows("idle"));
        CHECK(is_same(page.pixels(), before));
    }
}

TEST_CASE("nothing is drawn while a pause stays as it is, and a tap on its lines does nothing") {
    Panel page(paused_view(rest(51, 6)));
    page.wait();
    const int drawn = page.drawn_areas();
    page.wait();
    CHECK(page.drawn_areas() == drawn);
    for (const lv_point_t line : {lv_point_t{240, 140}, lv_point_t{240, 162}}) {
        page.tap(line);
        CHECK(page.app.stores == 0);
        CHECK(page.shows("resting, at most 51 min"));
    }
}

// Wherever the knob stands, the two lines cover nothing but the background.
TEST_CASE("the longest lines fit into the ring") {
    for (int half_degrees = 10; half_degrees <= 60; ++half_degrees) {
        const float target_c = static_cast<float>(half_degrees) / 2.0F;
        View view = heating_view(HeatingMode::Heat, target_c);
        view.boiler.activity = "";
        Panel page(view);
        page.wait();
        const auto empty = page.pixels();
        page.app.view.boiler.activity = "idle";
        // 44 is the widest number with two digits.
        page.app.view.pause = wait(44);
        page.wait();
        REQUIRE(page.shows("waiting, at most 44 min"));
        CHECK_MESSAGE(covered_pixels(empty, page.pixels()) == 0, target_c);
        page.app.view.pause = rest(44, 44);
        page.wait();
        REQUIRE(page.shows("burner protection: last burn 44 min"));
        CHECK_MESSAGE(covered_pixels(empty, page.pixels()) == 0, target_c);
    }
}

}  // namespace
