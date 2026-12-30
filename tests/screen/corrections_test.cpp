#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "panel.h"

// Faults of the original that the dials leave out (ot3/screen/corrections.h). What the original does is tested in
// heating_target_test.cpp and water_page_test.cpp; the other pages have both in their own files.
namespace {

using ot3::screen::Corrections;
using ot3::screen::HeatingMode;
using ot3::screen::kAsTheOriginal;
using ot3::screen::kUnknown;
using ot3::screen::View;
using ot3::screen_test::heating_view;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

constexpr lv_point_t kMinus{202, 438};
constexpr lv_point_t kPlus{278, 438};
constexpr lv_point_t kWaterTile{350, 146};
constexpr lv_coord_t kScreenWidth = 480;
constexpr lv_coord_t kStatusTop = 150;
constexpr lv_coord_t kStatusBottom = 185;

TEST_CASE("B86: a target from elsewhere is shown as it is and stays as it is") {
    Panel page(heating_view(HeatingMode::Heat, 21.3F));
    CHECK(page.shows("21.3\u00b0C"));
    CHECK(page.rings() == std::vector<int>{2130});
    for (const float target_c : {21.7F, 5.2F, 29.9F}) {
        page.app.view.heating.room_target_c = target_c;
        page.wait();
        CHECK(page.app.view.heating.room_target_c == target_c);
    }
    page.app.view.heating.mode = HeatingMode::Manual;
    page.app.view.heating.flow_target_max_c = 60.0F;
    page.app.view.heating.flow_target_c = 45.3F;
    page.wait();
    CHECK(page.shows("45.3\u00b0C"));
    page.app.view.heating.mode = HeatingMode::Off;
    page.app.view.heating.room_target_c = 21.3F;
    page.wait();
    CHECK(page.shows("21.3\u00b0C"));
    CHECK(page.app.stores == 0);
}

TEST_CASE("B86: a step from a target between two steps ends on a step") {
    struct Step {
        float from_c;
        lv_point_t button;
        float to_c;
    };
    for (const Step& step :
         {Step{21.3F, kPlus, 22.0F}, Step{21.3F, kMinus, 21.0F}, Step{21.2F, kPlus, 21.5F}, Step{21.5F, kPlus, 22.0F},
          Step{29.5F, kPlus, 30.0F}, Step{29.7F, kPlus, 29.7F}, Step{5.2F, kMinus, 5.2F}}) {
        CAPTURE(step.from_c);
        Panel page(heating_view(HeatingMode::Heat, step.from_c));
        page.tap(step.button);
        CHECK(page.app.view.heating.room_target_c == step.to_c);
    }
}

TEST_CASE("B86: a rounded sum above the limit is not stored, the sum itself is") {
    View view = heating_view(HeatingMode::Heat, 26.0F);
    view.heating.room_target_step_c = 2.0F;
    view.heating.room_target_max_c = 29.0F;
    Panel page(view);
    page.app.view.heating.room_target_c = 27.0F;
    page.wait();
    page.tap(kPlus);
    CHECK(page.app.view.heating.room_target_c == 29.0F);
}

TEST_CASE("B86: a target that is no number is shown as the lowest one and not stored") {
    Panel page(heating_view(HeatingMode::Heat, kUnknown));
    CHECK(page.shows("5.0\u00b0C"));
    CHECK(page.app.stores == 0);
}

TEST_CASE("B86: hot water") {
    View view = normal_view();
    view.water.is_on = true;
    view.water.target_c = 47.5F;
    Panel panel(view);
    panel.tap(kMenuButton);
    panel.tap(kWaterTile);
    CHECK(panel.shows("47.5\u00b0C"));
    CHECK(panel.app.stores == 0);
    panel.tap(kPlus);
    CHECK(panel.app.view.water.target_c == 48.0F);
    CHECK(panel.app.stores == 1);
}

TEST_CASE("B88: the lowest target is shown right after a start") {
    Corrections corrections = kAsTheOriginal;
    SUBCASE("alone") {
        corrections.lowest_target_shown = true;
    }
    SUBCASE("with all others") {
        corrections = {};
    }
    Panel page(heating_view(HeatingMode::Heat, 5.0F), corrections);
    CHECK(page.shows("5.0\u00b0C"));
    CHECK(page.app.stores == 0);
}

TEST_CASE("B114: the status of hot water is the one of the web page") {
    View view = normal_view();
    view.water.is_on = false;
    view.water.is_heating = true;
    Panel panel(view);
    panel.tap(kMenuButton);
    panel.tap(kWaterTile);
    CHECK(panel.shows("Off"));
    panel.app.view.water.is_on = true;
    panel.wait();
    CHECK(panel.shows("Heating"));
    panel.app.view.water.is_heating = false;
    panel.wait();
    CHECK(panel.shows("Idle"));
}

TEST_CASE("B115: a held button adds no step when it is released, but a slow tap still counts") {
    constexpr std::uint32_t kLongTapMs = 450;
    constexpr std::uint32_t kHoldMs = 1000;
    Panel page(heating_view(HeatingMode::Heat, 20.0F));
    for (const lv_point_t button : {kPlus, kMinus}) {
        CAPTURE(button.x);
        const float before_c = page.app.view.heating.room_target_c;
        page.press(button, kHoldMs);
        const float held_c = page.app.view.heating.room_target_c;
        CHECK(held_c != before_c);
        page.lift();
        CHECK(page.app.view.heating.room_target_c == held_c);
        const int stores = page.app.stores;
        page.hold(button, kLongTapMs);
        CHECK(page.app.stores == stores + 1);
        page.tap(button);
        CHECK(page.app.stores == stores + 2);
    }
}

// Columns in the height of the status line where a pixel is lit: first and last.
struct Extent {
    int first = kScreenWidth;
    int last = -1;
    bool operator==(const Extent&) const = default;
};
Extent status_extent(const Panel& panel, lv_color_t color) {
    Extent extent;
    for (int y = kStatusTop; y < kStatusBottom; ++y) {
        for (int x = 0; x < kScreenWidth; ++x) {
            if (panel.pixels().at(static_cast<std::size_t>((y * kScreenWidth) + x)).full == color.full) {
                extent.first = std::min(extent.first, x);
                extent.last = std::max(extent.last, x);
            }
        }
    }
    return extent;
}

TEST_CASE("B116: a status line that is too long moves, others stand where they stood") {
    constexpr std::uint32_t kError = 0xde3441;
    constexpr int kFirstColumn = 40;
    constexpr int kLastColumn = 439;
    View view = heating_view(HeatingMode::Heat);
    view.system.trouble = "MQTT error: Bad username or password (CONNACK 5 NOT_AUTHORIZED)";
    Panel panel(view);
    const std::vector<lv_color_t> before = panel.pixels();
    const lv_color_t color = lv_color_hex(kError);
    REQUIRE(status_extent(panel, color).last > 0);
    for (int i = 0; i < 20; ++i) {
        panel.wait();
        CHECK(status_extent(panel, color).first >= kFirstColumn);
        CHECK(status_extent(panel, color).last <= kLastColumn);
    }
    const bool is_same = std::equal(before.begin(), before.end(), panel.pixels().begin(),
                                    [](lv_color_t one, lv_color_t other) { return one.full == other.full; });
    CHECK_FALSE(is_same);

    panel.app.view.system.trouble = "MQTT error: Connection refused";
    panel.wait();
    Panel original(panel.app.view, kAsTheOriginal);
    CHECK(status_extent(panel, color) == status_extent(original, color));
    const int areas = panel.drawn_areas();
    panel.wait();
    CHECK(panel.drawn_areas() == areas);
}

TEST_CASE("B116: a status line that stands still is visible as a whole") {
    constexpr std::uint32_t kError = 0xde3441;
    constexpr int kFirstColumn = 40;  // of the ring, which cuts off what lies outside
    constexpr int kLastColumn = 439;
    constexpr std::size_t kMost = 100;
    View view = heating_view(HeatingMode::Heat);
    std::string error = "MQTT error: Connection refused ";
    Panel panel(view);
    Extent widest;
    while (error.size() < kMost) {
        error += "i";
        panel.app.view.system.trouble = error;
        panel.wait();
        const Extent extent = status_extent(panel, lv_color_hex(kError));
        const int areas = panel.drawn_areas();
        panel.wait();
        panel.wait();
        if (panel.drawn_areas() != areas) {
            break;
        }
        widest = extent;
    }
    CHECK(error.size() < kMost);
    CHECK(widest.first > kFirstColumn);
    CHECK(widest.first < kFirstColumn + 10);
    CHECK(widest.last < kLastColumn);
}

}  // namespace
