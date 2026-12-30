#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "panel.h"
#include "wifi_panel.h"

// What the WiFi page says about the network: stored or not, and why there is no connection (decision 61).
namespace {

using ot3::screen::kAsTheOriginal;
using ot3::screen::WifiKeeping;
using ot3::screen::WifiTrouble;
using ot3::screen::WifiView;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::Panel;
using ot3::screen_test::wifi::found_view;
using ot3::screen_test::wifi::kLetterS;
using ot3::screen_test::wifi::kList;
using ot3::screen_test::wifi::kOk;
using ot3::screen_test::wifi::kSecondLine;
using ot3::screen_test::wifi::open_wifi;
using ot3::screen_test::wifi::reopen_wifi;

using Texts = std::vector<std::string>;

TEST_CASE("the message and the restart come when the network is stored, once, and not before") {
    Panel panel(found_view());
    open_wifi(panel);
    panel.app.view.wifi.keeping = WifiKeeping::Storing;
    panel.tap(kOk);
    CHECK_FALSE(panel.shows("WiFi settings updated."));
    panel.tap(kMenuButton);  // no way out for this moment
    CHECK(panel.shows("WiFi Settings"));
    CHECK(panel.app.restarts == 0);
    panel.app.before_restart = [&] { CHECK(panel.shows("WiFi settings updated.")); };
    panel.app.view.wifi.keeping = WifiKeeping::Stored;
    panel.wait();
    panel.wait();
    CHECK(panel.app.restarts == 1);
    CHECK(panel.app.stores == 1);
}

TEST_CASE("a network that could not be stored: no restart, a line until the next OK or until the page is left") {
    Panel panel(found_view());
    open_wifi(panel);
    panel.tap(kList);
    panel.tap(kSecondLine);
    panel.tap(kLetterS);
    panel.app.view.wifi.keeping = WifiKeeping::Failed;
    panel.app.view.wifi.trouble = WifiTrouble::NotFound;
    panel.tap(kOk);
    CHECK(panel.shows("Not saved, please try again"));
    CHECK_FALSE(panel.shows("Network not found: "));
    CHECK_FALSE(panel.shows("WiFi settings updated."));
    CHECK(panel.app.restarts == 0);
    CHECK(panel.choices() == Texts{"Caf\u00e9"});
    SUBCASE("the page is left") {
        reopen_wifi(panel);
        CHECK_FALSE(panel.shows("Not saved, please try again"));
        CHECK(panel.shows("Network not found: "));
    }
    SUBCASE("OK again") {
        panel.app.view.wifi.keeping = WifiKeeping::Storing;
        panel.tap(kOk);
        CHECK_FALSE(panel.shows("Not saved, please try again"));
        CHECK(panel.app.stores == 2);
        panel.app.view.wifi.keeping = WifiKeeping::Stored;
        panel.wait();
        CHECK(panel.app.restarts == 1);
    }
    CHECK(panel.app.wifi_password == "s");
}

TEST_CASE("as in the original, the message and the restart come in any case") {
    Panel panel(found_view(), kAsTheOriginal);
    open_wifi(panel);
    panel.app.view.wifi.keeping = WifiKeeping::Failed;
    panel.tap(kOk);
    CHECK(panel.shows("WiFi settings updated."));
    CHECK(panel.app.restarts == 1);
}

/// The part of the screen in which two pictures differ, first and last column and row.
struct Area {
    std::size_t left = 0;
    std::size_t right = 0;
    std::size_t top = 0;
    std::size_t bottom = 0;
};
std::optional<Area> difference(const std::vector<lv_color_t>& one, const std::vector<lv_color_t>& other) {
    constexpr std::size_t kWidth = 480;
    std::optional<Area> area;
    REQUIRE(one.size() == other.size());
    for (std::size_t i = 0; i < one.size(); ++i) {
        if (one[i].full != other[i].full) {
            const std::size_t x = i % kWidth;
            const std::size_t y = i / kWidth;
            area = area.value_or(Area{.left = x, .right = x, .top = y, .bottom = y});
            area =
                Area{.left = std::min(area->left, x), .right = std::max(area->right, x), .top = area->top, .bottom = y};
        }
    }
    return area;
}

std::vector<lv_color_t> picture_of_the_original(WifiTrouble trouble) {
    Panel panel(found_view(), kAsTheOriginal);
    panel.app.view.wifi.trouble = trouble;
    open_wifi(panel);
    return panel.pixels();
}

TEST_CASE("a line says why there is no connection; without a reason the page is that of the original") {
    const std::vector<lv_color_t> original = picture_of_the_original(WifiTrouble::NotFound);
    Panel panel(found_view());
    open_wifi(panel);
    CHECK_FALSE(difference(panel.pixels(), original).has_value());

    WifiView& wifi = panel.app.view.wifi;
    for (const std::string_view name : {"Home", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", "two\nlines"}) {
        CAPTURE(name);
        panel.app.view.network.stored_name = name;
        wifi.trouble = WifiTrouble::NotFound;
        panel.wait();
        CHECK(panel.shows("Network not found: " + std::string(name)));
        const std::optional<Area> line = difference(panel.pixels(), original);
        REQUIRE(line.has_value());
        CHECK(line->top >= 98);
        CHECK(line->bottom < 136);
        if (name == "Home") {
            CHECK(line->left + line->right == doctest::Approx(480).epsilon(0.01));  // in the middle
        }
        wifi.trouble = WifiTrouble::CheckPassword;
        panel.wait();
        CHECK(panel.shows("Check the password: " + std::string(name)));
    }
    const int drawn = panel.drawn_areas();
    panel.wait();
    CHECK(panel.drawn_areas() == drawn);
    wifi.trouble = WifiTrouble::None;
    panel.wait();
    CHECK_FALSE(difference(panel.pixels(), original).has_value());
}

TEST_CASE("the line with a long name is cut at its end, so that the reason stays readable") {
    Panel panel(found_view());
    open_wifi(panel);
    WifiView& wifi = panel.app.view.wifi;
    wifi.trouble = WifiTrouble::CheckPassword;
    panel.app.view.network.stored_name = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
    panel.wait();
    const std::vector<lv_color_t> all = panel.pixels();
    panel.app.view.network.stored_name = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWi";
    panel.wait();
    CHECK_FALSE(difference(panel.pixels(), all).has_value());
    panel.app.view.network.stored_name = "iWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
    panel.wait();
    CHECK(difference(panel.pixels(), all).has_value());
}

}  // namespace
