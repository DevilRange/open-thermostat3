#pragma once
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "panel.h"

// Places and views for the tests of the sensor page.
namespace ot3::screen_test {

inline constexpr lv_point_t kSensorTile{130, 374};
inline constexpr lv_point_t kBuiltIn{100, 193};
inline constexpr lv_point_t kExternal{240, 193};
inline constexpr lv_point_t kMqtt{380, 193};
inline constexpr lv_point_t kBluetooth{240, 303};
inline constexpr lv_point_t kList{214, 402};
inline constexpr lv_point_t kArrow{422, 402};
// Lines of an open list with three lines.
inline constexpr lv_point_t kFirstLine{200, 285};
inline constexpr lv_point_t kSecondLine{200, 317};
inline constexpr lv_point_t kThirdLine{200, 350};
inline constexpr lv_point_t kLowerEdge{200, 380};
inline constexpr lv_point_t kNothing{40, 150};

inline constexpr std::array<std::string_view, 3> kFound = {"a4:c1:38:12:34:56", "a4:c1:38:ab:cd:ef",
                                                           "a4:c1:38:00:11:22"};
inline const std::string kAllLines = "a4:c1:38:12:34:56\na4:c1:38:ab:cd:ef\na4:c1:38:00:11:22";

inline screen::View bluetooth_view(std::string_view stored = {}) {
    screen::View view = normal_view();
    view.room_sensor.source = screen::SensorSource::Bluetooth;
    view.bluetooth = {.is_scanning = false, .stored_address = stored, .found = kFound};
    return view;
}

inline void open_sensor(Panel& panel) {
    panel.tap(kMenuButton);
    panel.tap(kSensorTile);
    REQUIRE(panel.shows("Sensor Settings"));
}

inline bool is_same_picture(const std::vector<lv_color_t>& one, const std::vector<lv_color_t>& other) {
    return std::equal(one.begin(), one.end(), other.begin(), other.end(),
                      [](lv_color_t left, lv_color_t right) { return left.full == right.full; });
}

}  // namespace ot3::screen_test
