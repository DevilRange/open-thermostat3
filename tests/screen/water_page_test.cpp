#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "panel.h"

// Rules of the hot-water page that no state of specs/vectors/05d-pages.json shows.
namespace {

using ot3::screen::Corrections;
using ot3::screen::HeatingMode;
using ot3::screen::kAsTheOriginal;
using ot3::screen::View;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::kPassMs;
using ot3::screen_test::kTurnMs;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

constexpr lv_point_t kWaterTile{350, 146};
constexpr lv_point_t kOn{211, 384};
constexpr lv_point_t kOff{269, 384};
constexpr lv_point_t kMinus{202, 438};
constexpr lv_point_t kPlus{278, 438};
constexpr lv_point_t kRingTop{240, 52};
constexpr lv_point_t kRingLeftOfTop{225, 53};

View water_view(bool is_on, float target_c) {
    View view = normal_view();
    view.water.is_on = is_on;
    view.water.target_c = target_c;
    return view;
}

void open_water(Panel& panel) {
    panel.tap(kMenuButton);
    panel.tap(kWaterTile);
    REQUIRE_FALSE(panel.shows("Central Heating"));
    REQUIRE(panel.rings().size() == 1);
}

TEST_CASE("the page shows zeros and an empty ring until its first values") {
    std::string status = "Heating";
    Corrections corrections = kAsTheOriginal;
    SUBCASE("original") {}
    SUBCASE("corrected") {
        status = "";
        corrections = {};
    }
    Panel panel(water_view(true, 55.0F), corrections);
    panel.tap(kMenuButton);
    panel.press(kWaterTile, kPassMs);
    panel.lift(kPassMs);
    CHECK(panel.texts() ==
          std::vector<std::string>{"WiFi: connecting...", "-", "+", "00.0\u00b0C", status, "00.0\u00b0C"});
    CHECK(panel.ring_lengths() == std::vector<int>{0});
    panel.wait();
    CHECK(panel.shows("48.0\u00b0C"));
    CHECK(panel.ring_lengths() == std::vector<int>{135});
}

TEST_CASE("hot water goes from 30 to 80 in steps of 1") {
    Panel panel(water_view(true, 31.0F));
    open_water(panel);
    CHECK(panel.app.stores == 0);
    panel.tap(kMinus);
    CHECK(panel.app.view.water.target_c == 30.0F);
    panel.tap(kMinus);
    CHECK(panel.app.view.water.target_c == 30.0F);
    CHECK(panel.app.stores == 1);
    panel.app.view.water.target_c = 79.0F;
    panel.wait();
    panel.tap(kPlus);
    CHECK(panel.app.view.water.target_c == 80.0F);
    panel.tap(kPlus);
    CHECK(panel.app.view.water.target_c == 80.0F);
    CHECK(panel.app.stores == 2);
    CHECK(panel.app.view.heating.room_target_c == 21.5F);
}

TEST_CASE("the ring of hot water cuts off to whole degrees") {
    Panel panel(water_view(true, 40.0F));
    open_water(panel);
    panel.hold(kRingTop, kTurnMs);
    CHECK(panel.app.view.water.target_c == 55.0F);  // the middle of 30 to 80
    panel.hold(kRingLeftOfTop, kTurnMs);            // 4.6 degrees of 270 further back: 54.1
    CHECK(panel.app.view.water.target_c == 54.0F);
    CHECK(panel.shows("54.0\u00b0C"));
    // Up to 54.8, never rounded up. Closer to the top LVGL, which counts in whole degrees, is at 55 already.
    for (lv_coord_t x = 226; x < 236; ++x) {
        panel.hold({x, 53}, kTurnMs);
        CHECK(panel.app.view.water.target_c == 54.0F);
    }
}

TEST_CASE("nothing is stored while hot water is off, and the ring returns") {
    Panel panel(water_view(false, 45.0F));
    open_water(panel);
    panel.tap(kPlus);
    panel.tap(kMinus);
    panel.hold(kRingTop, kTurnMs);
    CHECK(panel.app.stores == 0);
    CHECK(panel.shows("45.0\u00b0C"));
}

TEST_CASE("the drop turns hot water on, the power sign off") {
    Panel panel(water_view(false, 45.0F));
    open_water(panel);
    panel.tap(kOn);
    CHECK(panel.app.view.water.is_on);
    panel.tap(kPlus);
    CHECK(panel.app.view.water.target_c == 46.0F);
    panel.tap(kOff);
    CHECK_FALSE(panel.app.view.water.is_on);
    CHECK(panel.app.view.heating.mode == HeatingMode::Heat);
}

TEST_CASE("as in the original, showing the hot-water target cuts off and limits the stored one (05d, S1)") {
    Panel panel(water_view(true, 47.5F), kAsTheOriginal);
    panel.tap(kMenuButton);
    CHECK(panel.app.stores == 0);  // the tile only shows
    panel.tap(kWaterTile);
    CHECK(panel.app.view.water.target_c == 47.0F);
    CHECK(panel.app.stores == 1);
    panel.app.view.water.target_c = 12.0F;
    panel.wait();
    CHECK(panel.app.view.water.target_c == 30.0F);
    panel.app.view.water.target_c = 95.0F;
    panel.wait();
    CHECK(panel.app.view.water.target_c == 80.0F);
}

TEST_CASE("while hot water is off only the shown target is cut off (05d, S1)") {
    Panel panel(water_view(false, 47.5F), kAsTheOriginal);
    open_water(panel);
    CHECK(panel.app.stores == 0);
    CHECK(panel.shows("47.0\u00b0C"));
}

}  // namespace
