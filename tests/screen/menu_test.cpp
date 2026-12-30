#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "panel.h"

// Rules of the two menu pages that no state of specs/vectors/05d-pages.json shows.
namespace {

using ot3::screen::View;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::kPassMs;
using ot3::screen_test::kTapMs;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

constexpr lv_point_t kNext{446, 256};
constexpr lv_point_t kPrevious{34, 256};
constexpr lv_point_t kHeatingTileCorner{30, 46};
constexpr lv_point_t kHeatingTileRing{50, 146};
constexpr lv_point_t kWaterTileCaption{350, 232};
constexpr lv_point_t kPlus{278, 440};

std::string network_text(std::optional<std::string_view> name, std::string_view address) {
    View view = normal_view();
    view.network.stored_name = name;
    view.network.station_address = address;
    Panel panel(view);
    panel.tap(kMenuButton);
    panel.tap(kNext);
    REQUIRE(panel.texts().size() == 6);  // address, four captions, name
    return panel.texts().at(2);
}

TEST_CASE("a temperature that nobody knows is two dashes on every page, in the original nan") {
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
    View view = normal_view();
    view.heating.room_c = kNan;
    view.water.temperature_c = kNan;
    for (const bool corrected : {true, false}) {
        const std::string unknown = corrected ? "--\u00b0C" : "nan\u00b0C";
        Panel panel(view, corrected ? ot3::screen::Corrections{} : ot3::screen::kAsTheOriginal);
        CHECK(panel.shows(unknown));
        panel.tap(kMenuButton);
        const std::vector<std::string> texts = panel.texts();
        CHECK(std::count(texts.begin(), texts.end(), unknown) == 2);  // both tiles
        panel.tap(kWaterTileCaption);
        CHECK(panel.shows(unknown));
    }
}

TEST_CASE("the arrows change between the menu pages") {
    Panel panel(normal_view());
    CHECK_FALSE(panel.shows("Hot Water"));
    panel.tap(kMenuButton);
    CHECK(panel.shows("Hot Water"));
    CHECK_FALSE(panel.shows("System Info"));
    panel.tap(kNext);
    CHECK_FALSE(panel.shows("Hot Water"));
    CHECK(panel.shows("System Info"));
    panel.tap(kPrevious);
    CHECK(panel.shows("Hot Water"));
    CHECK_FALSE(panel.shows("System Info"));
}

TEST_CASE("a tap anywhere on a tile opens its page; touching its ring changes nothing") {
    Panel panel(normal_view());
    panel.tap(kMenuButton);
    panel.tap(kWaterTileCaption);
    CHECK_FALSE(panel.shows("Central Heating"));
    CHECK(panel.shows("55.0\u00b0C"));
    panel.tap(kMenuButton);
    CHECK(panel.shows("Central Heating"));
    panel.tap(kHeatingTileRing);
    CHECK(panel.shows("off") == false);
    CHECK(panel.shows("idle"));
    panel.tap(kMenuButton);
    panel.tap(kHeatingTileCorner);
    CHECK(panel.shows("idle"));
    CHECK(panel.app.stores == 0);
    panel.tap(kPlus);
    CHECK(panel.app.view.heating.room_target_c == 22.0F);
}

TEST_CASE("a tile opens its page when the finger is lifted, however long it was there") {
    for (const std::uint32_t time_ms : {120U, 2000U}) {
        Panel panel(normal_view());
        panel.tap(kMenuButton);
        panel.press(kWaterTileCaption, time_ms);
        CHECK(panel.shows("Central Heating"));
        panel.lift();
        CHECK_FALSE(panel.shows("Central Heating"));
    }
}

TEST_CASE("the rings of the menu are empty until their first value") {
    Panel panel(normal_view());
    panel.press(kMenuButton, kPassMs);
    panel.lift(kPassMs);
    CHECK(panel.ring_lengths() == std::vector<int>{0, 0});
    panel.wait();
    CHECK(panel.ring_lengths() == std::vector<int>{178, 135});
}

TEST_CASE("the second menu page is up to date when it appears") {
    Panel panel(normal_view());
    panel.tap(kMenuButton);
    panel.app.view.network.stored_name = "Changed";
    panel.press(kNext, kTapMs);
    CHECK_FALSE(panel.shows("System Info"));
    panel.lift(kPassMs);
    CHECK(panel.shows("System Info"));
    CHECK(panel.shows("Changed\ndisconnected"));
}

TEST_CASE("the menu button opens the first menu page, also after the second one was used") {
    Panel panel(normal_view());
    panel.tap(kMenuButton);
    panel.tap(kNext);
    panel.tap(kPrevious);
    panel.tap(kHeatingTileCorner);
    panel.tap(kMenuButton);
    CHECK(panel.shows("Schedule"));
}

TEST_CASE("the menu shows a target that is no multiple of the step as it is and does not store it") {
    Panel panel(normal_view());
    panel.tap(kMenuButton);
    panel.app.view.heating.room_target_c = 21.3F;
    panel.app.view.water.target_c = 47.6F;
    panel.wait();
    CHECK(panel.shows("21.3\u00b0C"));
    CHECK(panel.shows("48\u00b0C"));
    CHECK(panel.rings() == std::vector<int>{2130, 476});
    CHECK(panel.app.stores == 0);
}

TEST_CASE("the WiFi tile names the stored network or what is wrong with it") {
    CHECK(network_text("Home", "10.0.0.2") == "Home");
    CHECK(network_text("Home", "") == "Home\ndisconnected");
    CHECK(network_text("", "") == "NOT CONFIGURED");
    CHECK(network_text(std::nullopt, "") == "CFG GET ERROR");
    const std::string longest(32, 'W');
    CHECK(network_text(longest, "10.0.0.2") == longest);
}

}  // namespace
