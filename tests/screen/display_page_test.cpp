#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "panel.h"

// Rules of the display page that no state of specs/vectors/05d-pages.json shows.
namespace {

using ot3::screen::DisplayView;
using ot3::screen::View;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

constexpr lv_point_t kNext{446, 256};
constexpr lv_point_t kDisplayTile{350, 146};
constexpr lv_point_t kDimMinus{298, 355};
constexpr lv_point_t kDimPlus{436, 355};
constexpr lv_point_t kOffMinus{298, 427};
constexpr lv_point_t kOffPlus{436, 427};
constexpr lv_coord_t kDimDigitsX = 332;
constexpr lv_coord_t kActiveY = 183;
constexpr lv_coord_t kDimmedY = 287;
constexpr lv_coord_t kSliderMiddle = 206;
constexpr lv_coord_t kBeforeSlider = 10;
constexpr lv_coord_t kBehindSlider = 470;
constexpr std::uint32_t kDragMs = 200;

View display_view(const DisplayView& display) {
    View view = normal_view();
    view.display = display;
    return view;
}

void open_display(Panel& panel) {
    panel.tap(kMenuButton);
    panel.tap(kNext);
    panel.tap(kDisplayTile);
    REQUIRE(panel.shows("Display Settings"));
}

TEST_CASE("every button changes its own time by one second") {
    Panel panel(normal_view());
    open_display(panel);
    CHECK(panel.app.stores == 0);
    panel.tap(kDimPlus);
    panel.tap(kDimPlus);
    CHECK(panel.app.view.display.dim_after_s == 32);
    CHECK(panel.shows("032"));
    panel.tap(kDimMinus);
    CHECK(panel.app.view.display.dim_after_s == 31);
    panel.tap(kOffPlus);
    CHECK(panel.app.view.display.off_after_s == 61);
    panel.tap(kOffMinus);
    panel.tap(kOffMinus);
    CHECK(panel.app.view.display.off_after_s == 59);
    CHECK(panel.shows("059"));
    CHECK(panel.app.stores == 6);
}

TEST_CASE("the times end at 0 and 255") {
    Panel panel(display_view({.brightness = 255, .dimmed_brightness = 150, .dim_after_s = 254, .off_after_s = 1}));
    open_display(panel);
    panel.tap(kDimPlus);
    panel.tap(kDimPlus);
    CHECK(panel.app.view.display.dim_after_s == 255);
    CHECK(panel.shows("255"));
    panel.tap(kOffMinus);
    panel.tap(kOffMinus);
    CHECK(panel.app.view.display.off_after_s == 0);
    CHECK(panel.shows("000"));
    CHECK(panel.app.stores == 2);
}

TEST_CASE("a tap on a digit makes it the one that changes, until another one is tapped") {
    // Places from the left edge of the box and steps: measured in the original.
    for (const auto& [x, step] :
         std::vector<std::pair<lv_coord_t, int>>{{12, 100}, {22, 100}, {32, 10}, {35, 10}, {38, 1}, {60, 1}}) {
        CAPTURE(x);
        Panel panel(normal_view());
        open_display(panel);
        panel.tap({static_cast<lv_coord_t>(kDimDigitsX + x), kDimMinus.y});
        CHECK(panel.app.stores == 0);
        panel.tap(kDimPlus);
        CHECK(panel.app.view.display.dim_after_s == 30 + step);
        panel.tap(kDimPlus);
        panel.tap(kDimMinus);
        CHECK(panel.app.view.display.dim_after_s == 30 + step);
        panel.tap(kOffPlus);
        CHECK(panel.app.view.display.off_after_s == 61);
    }
}

TEST_CASE("a large step ends at the limits") {
    Panel panel(display_view({.brightness = 255, .dimmed_brightness = 150, .dim_after_s = 200, .off_after_s = 60}));
    open_display(panel);
    panel.tap({kDimDigitsX + 12, kDimMinus.y});
    panel.tap(kDimPlus);
    CHECK(panel.app.view.display.dim_after_s == 255);
    panel.tap(kDimMinus);
    panel.tap(kDimMinus);
    panel.tap(kDimMinus);
    CHECK(panel.app.view.display.dim_after_s == 0);
}

TEST_CASE("the upper slider stores the brightness while it moves, up to both ends") {
    Panel panel(normal_view());
    open_display(panel);
    panel.press({kSliderMiddle, kActiveY}, kDragMs);
    const std::uint8_t middle = panel.app.view.display.brightness;
    CHECK(middle > 120);
    CHECK(middle < 136);
    CHECK(panel.shows(std::to_string(middle)));
    CHECK_FALSE(panel.app.shows_dimmed_brightness);
    panel.press({kBeforeSlider, kActiveY}, kDragMs);
    CHECK(panel.app.view.display.brightness == 0);
    CHECK(panel.shows("0"));
    panel.press({kBehindSlider, kActiveY}, kDragMs);
    CHECK(panel.app.view.display.brightness == 255);
    panel.lift();
    CHECK(panel.app.view.display.dimmed_brightness == 150);
}

TEST_CASE("the panel takes the dimmed brightness only while the lower slider is held") {
    Panel panel(normal_view());
    open_display(panel);
    CHECK_FALSE(panel.app.shows_dimmed_brightness);
    panel.press({kSliderMiddle, kDimmedY}, kDragMs);
    CHECK(panel.app.shows_dimmed_brightness);
    panel.press({kBehindSlider, kDimmedY}, kDragMs);
    CHECK(panel.app.shows_dimmed_brightness);
    CHECK(panel.app.view.display.dimmed_brightness == 255);
    CHECK(panel.app.view.display.brightness == 255);
    panel.lift();
    CHECK_FALSE(panel.app.shows_dimmed_brightness);
}

TEST_CASE("a finger that rests on a slider stores nothing more, but wins over a value from elsewhere") {
    Panel panel(normal_view());
    open_display(panel);
    panel.press({kSliderMiddle, kDimmedY}, kDragMs);
    const std::uint8_t chosen = panel.app.view.display.dimmed_brightness;
    const int stores = panel.app.stores;
    panel.wait();
    CHECK(panel.app.stores == stores);
    panel.app.view.display.dimmed_brightness = 77;
    panel.wait();
    CHECK(panel.app.view.display.dimmed_brightness == chosen);
    CHECK(panel.app.stores == stores + 1);
    panel.lift();
    CHECK(panel.shows(std::to_string(chosen)));
    CHECK(panel.app.stores == stores + 1);
}

// Measured in the original: 30 becomes 38 after 1.5 s, and the release adds nothing.
TEST_CASE("a held button repeats") {
    constexpr std::uint32_t kHoldMs = 1500;
    Panel panel(display_view({.brightness = 255, .dimmed_brightness = 150, .dim_after_s = 30, .off_after_s = 60}));
    open_display(panel);
    panel.press(kDimPlus, kHoldMs);
    CHECK(panel.app.view.display.dim_after_s == 38);
    panel.lift();
    CHECK(panel.app.view.display.dim_after_s == 38);
    panel.hold(kDimMinus, kHoldMs);
    CHECK(panel.app.view.display.dim_after_s == 30);
    panel.hold(kOffPlus, kHoldMs);
    CHECK(panel.app.view.display.off_after_s == 68);
    panel.hold(kOffMinus, kHoldMs);
    CHECK(panel.app.view.display.off_after_s == 60);
}

}  // namespace
