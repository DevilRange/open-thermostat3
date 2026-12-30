#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>
#include <vector>

#include "panel.h"

// Rules of the bar and of the screen as a whole that no state of specs/vectors/05d-pages.json shows.
namespace {

using ot3::screen::HeatingMode;
using ot3::screen::kAsTheOriginal;
using ot3::screen::SensorSource;
using ot3::screen::View;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::kPanelSize;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

constexpr lv_point_t kNext{446, 256};
constexpr lv_point_t kWaterTile{350, 146};
constexpr lv_point_t kSensorTile{130, 374};
constexpr lv_point_t kDisplayTile{350, 146};

void check_nothing_is_drawn(Panel& panel) {
    panel.wait();
    const int areas = panel.drawn_areas();
    CHECK(areas > 0);
    panel.wait();
    CHECK(panel.drawn_areas() == areas);
}

std::vector<std::uint16_t> picture_of_the_bar(const Panel& panel) {
    constexpr std::ptrdiff_t kBarPixels = 32 * kPanelSize;
    std::vector<std::uint16_t> picture;
    std::transform(panel.pixels().begin(), panel.pixels().begin() + kBarPixels, std::back_inserter(picture),
                   [](lv_color_t color) { return color.full; });
    return picture;
}

TEST_CASE("the built-in sensor stands in: text and temperature are there, the Bluetooth icon is as after a failure") {
    View view = normal_view();
    view.room_sensor = {.source = SensorSource::Bluetooth, .works = true, .on_fallback = false};
    Panel panel(view);
    const std::vector<std::uint16_t> working = picture_of_the_bar(panel);
    CHECK_FALSE(panel.shows("Built-in sensor in use"));

    panel.app.view.room_sensor.on_fallback = true;
    panel.app.view.system.trouble = "Built-in sensor in use";
    panel.wait();
    const std::vector<std::uint16_t> on_fallback = picture_of_the_bar(panel);
    CHECK(panel.shows("Built-in sensor in use"));
    CHECK(panel.shows("20.0°C"));

    panel.app.view.room_sensor = {.source = SensorSource::Bluetooth, .works = false, .on_fallback = false};
    panel.app.view.system.trouble = "Sensor error";
    panel.wait();
    CHECK(panel.shows("Sensor error"));
    CHECK(on_fallback == picture_of_the_bar(panel));
    CHECK(on_fallback != working);
}

TEST_CASE("nothing is drawn while nothing changes") {
    Panel panel(normal_view());
    check_nothing_is_drawn(panel);
    panel.tap(kMenuButton);
    check_nothing_is_drawn(panel);
    panel.tap(kNext);
    check_nothing_is_drawn(panel);
    panel.tap(kDisplayTile);
    CHECK(panel.shows("Display Settings"));
    check_nothing_is_drawn(panel);
}

TEST_CASE("nothing is drawn while the list of the sensor page stays the same") {
    constexpr std::array<std::string_view, 2> kFound = {"a4:c1:38:12:34:56", "a4:c1:38:ab:cd:ef"};
    View view = normal_view();
    view.room_sensor.source = SensorSource::Bluetooth;
    view.bluetooth = {.is_scanning = false, .stored_address = kFound[1], .found = kFound};
    Panel panel(view);
    panel.tap(kMenuButton);
    panel.tap(kSensorTile);
    CHECK(panel.shows("Sensor Settings"));
    check_nothing_is_drawn(panel);
}

TEST_CASE("nothing is drawn either while a target outside of the limits stays") {
    View view = normal_view();
    view.heating.mode = HeatingMode::Off;
    view.heating.room_target_c = 33.0F;
    view.water.is_on = false;
    view.water.target_c = 85.0F;
    Panel panel(view, kAsTheOriginal);
    check_nothing_is_drawn(panel);
    panel.tap(kMenuButton);
    check_nothing_is_drawn(panel);
    panel.tap(kWaterTile);
    CHECK(panel.shows("80.0\u00b0C"));
    check_nothing_is_drawn(panel);
}

TEST_CASE("the address in the home network goes before the one of the own network") {
    View view = normal_view();
    view.network.station_address = "10.0.0.2";
    view.network.setup_address = "10.0.0.3";
    CHECK(Panel(view).texts().front() == "10.0.0.2");
}

TEST_CASE("the bar is up to date on the menu pages, too") {
    Panel panel(normal_view());
    panel.tap(kMenuButton);
    panel.app.view.network.station_address = "10.0.0.2";
    panel.wait();
    CHECK(panel.texts().front() == "10.0.0.2");
    panel.tap(kNext);
    panel.app.view.network.station_address = "10.0.0.4";
    panel.wait();
    CHECK(panel.texts().front() == "10.0.0.4");
}

}  // namespace
