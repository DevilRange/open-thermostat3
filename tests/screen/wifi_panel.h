#pragma once
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "panel.h"

// Places to touch on the WiFi page, for the tests about it.
// A namespace of its own, because sensor_panel.h uses the same names.
namespace ot3::screen_test::wifi {

inline constexpr lv_point_t kNext{446, 256};
inline constexpr lv_point_t kWifiTile{130, 146};
inline constexpr lv_point_t kList{214, 160};
inline constexpr lv_point_t kSecondLine{200, 250};
inline constexpr lv_point_t kThirdLine{200, 285};
inline constexpr lv_point_t kArrow{438, 160};
// Keys.
inline constexpr lv_point_t kLetterE{146, 321};
inline constexpr lv_point_t kLetterS{133, 360};
inline constexpr lv_point_t kBackspace{431, 321};
inline constexpr lv_point_t kKeyboardSymbol{52, 438};
inline constexpr lv_point_t kOk{427, 438};
inline constexpr lv_point_t kEnter{423, 360};
inline constexpr lv_point_t kLeft{116, 438};
inline constexpr std::uint32_t kUntilHiddenMs = 1600;  // the last letter stays readable for 1.5 s

inline constexpr std::array<std::string_view, 3> kNetworks = {"Home", "Caf\u00e9", "A network name with 32 letters.."};

inline const std::string kAllLines = "Home\nCaf\u00e9\nA network name with 32 letters..";

inline screen::View found_view() {
    screen::View view = normal_view();
    view.wifi = {.scan = screen::WifiScan::Done, .found = kNetworks, .needs_password = {}};
    return view;
}

inline void open_wifi(Panel& panel) {
    panel.tap(kMenuButton);
    panel.tap(kNext);
    panel.tap(kWifiTile);
    REQUIRE(panel.shows("WiFi Settings"));
}

inline void reopen_wifi(Panel& panel) {
    panel.tap(kMenuButton);
    CHECK_FALSE(panel.shows("WiFi Settings"));
    panel.tap(kNext);
    panel.tap(kWifiTile);
    REQUIRE(panel.shows("WiFi Settings"));
}

}  // namespace ot3::screen_test::wifi
