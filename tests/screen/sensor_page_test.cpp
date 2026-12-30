#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sensor_panel.h"

// Rules of the sensor page that no state of specs/vectors/05d-pages.json shows: source, scan and what the menu button
// stores in the original.
namespace {

using ot3::screen::kAsTheOriginal;
using ot3::screen::SensorSource;
using ot3::screen_test::bluetooth_view;
using ot3::screen_test::is_same_picture;
using ot3::screen_test::kAllLines;
using ot3::screen_test::kArrow;
using ot3::screen_test::kBluetooth;
using ot3::screen_test::kBuiltIn;
using ot3::screen_test::kExternal;
using ot3::screen_test::kList;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::kMqtt;
using ot3::screen_test::kNothing;
using ot3::screen_test::kSecondLine;
using ot3::screen_test::kSensorTile;
using ot3::screen_test::kThirdLine;
using ot3::screen_test::normal_view;
using ot3::screen_test::open_sensor;
using ot3::screen_test::Panel;

using Texts = std::vector<std::string>;

constexpr std::uint32_t kTurnMs = 2000;

TEST_CASE("a tap on a tile chooses the source at once") {
    Panel panel(normal_view());
    open_sensor(panel);
    const std::vector<std::pair<lv_point_t, SensorSource>> tiles = {{kExternal, SensorSource::External},
                                                                    {kMqtt, SensorSource::Mqtt},
                                                                    {kBluetooth, SensorSource::Bluetooth},
                                                                    {kBuiltIn, SensorSource::BuiltIn}};
    for (const auto& [place, source] : tiles) {
        panel.tap(place);
        CHECK(panel.app.view.room_sensor.source == source);
    }
    CHECK(panel.app.stores == 4);
}

// The rules of the scan and of the list were measured in the original.
TEST_CASE(
    "one scan per start of the device begins by itself, once Bluetooth is the source; then the arrow starts them") {
    Panel panel(normal_view());
    open_sensor(panel);
    panel.tap(kArrow);  // not there yet
    CHECK(panel.app.bluetooth_scans == 0);
    panel.tap(kBluetooth);
    CHECK(panel.app.bluetooth_scans == 1);
    panel.tap(kBluetooth);
    panel.tap(kBuiltIn);
    panel.tap(kBluetooth);
    panel.tap(kMenuButton);
    panel.tap(kSensorTile);
    CHECK(panel.app.bluetooth_scans == 1);
    panel.tap(kArrow);
    CHECK(panel.app.bluetooth_scans == 2);
}

TEST_CASE("the arrow empties the list, but only if it starts a scan") {
    constexpr std::array<std::string_view, 2> kOthers = {"a4:c1:38:66:66:66", "a4:c1:38:12:34:56"};
    Panel panel(bluetooth_view("a4:c1:38:12:34:56"));
    open_sensor(panel);
    panel.app.view.bluetooth.found = {};
    std::string lines = kAllLines;
    SUBCASE("one runs already") {
        panel.app.view.bluetooth.is_scanning = true;
        panel.tap(kArrow);
    }
    SUBCASE("Bluetooth is not ready") {
        panel.app.is_bluetooth_ready = false;
        panel.tap(kArrow);
    }
    SUBCASE("started") {
        SUBCASE("list closed") {}
        SUBCASE("list open") {
            panel.tap(kList);
        }
        panel.tap(kArrow);
        CHECK_FALSE(panel.shows(kAllLines));
        panel.app.view.bluetooth.found = kOthers;
        panel.wait();
        lines = "a4:c1:38:12:34:56\na4:c1:38:66:66:66";
    }
    panel.tap(kList);
    CHECK(panel.shows(lines));
}

TEST_CASE("as in the original, a new scan keeps the number of the chosen line, not the address (B132)") {
    constexpr std::array<std::string_view, 1> kOne = {"a4:c1:38:77:77:77"};
    constexpr std::array<std::string_view, 3> kOthers = {"a4:c1:38:77:77:77", "a4:c1:38:88:88:88", "a4:c1:38:00:11:22"};
    Panel panel(bluetooth_view(), kAsTheOriginal);
    open_sensor(panel);
    panel.tap(kList);
    panel.tap(kSecondLine);
    CHECK(panel.choices() == Texts{"a4:c1:38:ab:cd:ef"});
    panel.app.view.bluetooth.found = {};
    panel.tap(kArrow);
    CHECK(panel.choices() == Texts{""});
    panel.app.view.bluetooth.found = kOne;
    panel.wait();
    CHECK(panel.choices() == Texts{""});
    panel.app.view.bluetooth.found = kOthers;
    panel.wait();
    CHECK(panel.choices() == Texts{"a4:c1:38:88:88:88"});
    panel.tap(kMenuButton);
    CHECK(panel.app.bluetooth_address == "a4:c1:38:88:88:88");
}

TEST_CASE("the arrow turns only while the scan runs") {
    Panel panel(bluetooth_view());
    open_sensor(panel);
    const auto is_moving = [&] {
        panel.wait();
        const int areas = panel.drawn_areas();
        panel.wait();
        return panel.drawn_areas() != areas;
    };
    CHECK_FALSE(is_moving());
    const std::vector<lv_color_t> at_rest = panel.pixels();
    panel.app.view.bluetooth.is_scanning = true;
    for (int turns = 0; turns < 3; ++turns) {
        CHECK(is_moving());
        panel.press(kNothing, kTurnMs);
        panel.lift();
    }
    panel.app.view.bluetooth.is_scanning = false;
    CHECK_FALSE(is_moving());
    CHECK(is_same_picture(at_rest, panel.pixels()));
}

TEST_CASE("the menu button stores the line in the field (05d, section 9; B67)") {
    Panel panel(bluetooth_view(), kAsTheOriginal);
    open_sensor(panel);
    CHECK(panel.choices() == Texts{"a4:c1:38:12:34:56"});
    SUBCASE("chosen") {
        panel.tap(kList);
        CHECK(panel.shows(kAllLines));
        panel.tap(kThirdLine);
        CHECK_FALSE(panel.shows(kAllLines));
        CHECK(panel.app.stores == 0);
        panel.tap(kMenuButton);
        CHECK(panel.app.bluetooth_address == "a4:c1:38:00:11:22");
        // The list and the choice are still there after a visit elsewhere.
        panel.tap(kSensorTile);
        CHECK(panel.choices() == Texts{"a4:c1:38:00:11:22"});
        panel.tap(kList);
        CHECK(panel.shows(kAllLines));
    }
    SUBCASE("never touched") {
        panel.tap(kMenuButton);
        CHECK(panel.app.bluetooth_address == "a4:c1:38:12:34:56");
    }
    CHECK(panel.app.stores == 1);
}

}  // namespace
