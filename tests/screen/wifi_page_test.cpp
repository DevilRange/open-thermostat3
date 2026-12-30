#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "panel.h"
#include "wifi_panel.h"

// Rules of the WiFi page that no state of specs/vectors/05d-pages.json shows.
namespace {

using ot3::screen::Corrections;
using ot3::screen::kAsTheOriginal;
using ot3::screen::WifiScan;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;
using ot3::screen_test::wifi::found_view;
using ot3::screen_test::wifi::kAllLines;
using ot3::screen_test::wifi::kArrow;
using ot3::screen_test::wifi::kBackspace;
using ot3::screen_test::wifi::kEnter;
using ot3::screen_test::wifi::kKeyboardSymbol;
using ot3::screen_test::wifi::kLeft;
using ot3::screen_test::wifi::kLetterE;
using ot3::screen_test::wifi::kLetterS;
using ot3::screen_test::wifi::kList;
using ot3::screen_test::wifi::kNetworks;
using ot3::screen_test::wifi::kNext;
using ot3::screen_test::wifi::kOk;
using ot3::screen_test::wifi::kSecondLine;
using ot3::screen_test::wifi::kThirdLine;
using ot3::screen_test::wifi::kUntilHiddenMs;
using ot3::screen_test::wifi::open_wifi;
using ot3::screen_test::wifi::reopen_wifi;

using Texts = std::vector<std::string>;

// The rules of the scan and of the list were measured in the original.
TEST_CASE("the page searches by itself until it has once found names") {
    Panel panel(normal_view());
    panel.wait();
    CHECK(panel.app.wifi_scans == 0);
    open_wifi(panel);
    CHECK(panel.app.wifi_scans == 1);
    panel.wait();
    reopen_wifi(panel);
    panel.tap(kArrow);  // without effect while a scan runs
    CHECK(panel.app.wifi_scans == 1);
    panel.app.view.wifi.scan = WifiScan::None;  // failed
    panel.wait();
    CHECK(panel.app.wifi_scans == 2);
    panel.app.view.wifi.scan = WifiScan::Done;  // nothing found
    reopen_wifi(panel);
    CHECK(panel.app.wifi_scans == 2);
    panel.tap(kArrow);
    CHECK(panel.app.wifi_scans == 3);
    panel.app.view.wifi = {.scan = WifiScan::Done, .found = kNetworks, .needs_password = {}};
    panel.wait();
    panel.app.view.wifi.scan = WifiScan::None;
    reopen_wifi(panel);
    CHECK(panel.app.wifi_scans == 3);
    CHECK(panel.choices() == Texts{"Home"});
    panel.tap(kArrow);
    CHECK(panel.app.wifi_scans == 4);
    CHECK(panel.app.stores == 0);
}

TEST_CASE("a scan that is refused is not asked for again") {
    Panel panel(normal_view());
    panel.app.refuses_wifi_scan = true;
    open_wifi(panel);
    panel.wait();
    reopen_wifi(panel);
    CHECK(panel.app.wifi_scans == 1);
    panel.tap(kArrow);
    CHECK(panel.app.wifi_scans == 2);
}

TEST_CASE("OK stores the chosen name and the typed password") {
    Panel panel(found_view());
    open_wifi(panel);
    panel.tap(kList);
    panel.tap(kSecondLine);
    CHECK(panel.choices() == Texts{"Caf\u00e9"});
    panel.tap(kLetterS);
    panel.tap(kLetterE);
    panel.tap(kLetterE);
    panel.tap(kBackspace);
    CHECK(panel.app.stores == 0);
    panel.tap(kOk);
    CHECK(panel.app.wifi_name == "Caf\u00e9");
    CHECK(panel.app.wifi_password == "se");
    CHECK(panel.app.stores == 1);
    CHECK(panel.shows("WiFi settings updated."));
    CHECK(panel.shows("Restarting..."));
}

TEST_CASE("as in the original, a name is stored with its first 19 bytes only (B24)") {
    Panel panel(found_view(), kAsTheOriginal);
    open_wifi(panel);
    panel.tap(kList);
    panel.tap(kThirdLine);
    CHECK(panel.choices() == Texts{"A network name with 32 letters.."});
    panel.tap(kOk);
    CHECK(panel.app.wifi_name == "A network name with");
    CHECK(panel.app.wifi_password.empty());
}

TEST_CASE("corrected, a name of 32 bytes is stored whole (B24)") {
    Panel panel(found_view());
    open_wifi(panel);
    panel.tap(kList);
    panel.tap(kThirdLine);
    panel.tap(kOk);
    CHECK(panel.app.wifi_name == kNetworks.back());
}

TEST_CASE("two names are not taken for one that looks like both in a row") {
    constexpr std::array<std::string_view, 1> kOne = {"Home-Guest"};
    constexpr std::array<std::string_view, 2> kTwo = {"Home", "Guest"};
    Panel panel(normal_view(), kAsTheOriginal);
    panel.app.view.wifi = {.scan = WifiScan::Done, .found = kOne, .needs_password = {}};
    open_wifi(panel);
    CHECK(panel.choices() == Texts{"Home-Guest"});
    panel.app.view.wifi.found = kTwo;
    panel.wait();
    CHECK(panel.choices() == Texts{"Home"});
}

TEST_CASE(
    "names that changed without a scan that the page has seen are taken over, also if only the last one differs") {
    constexpr std::array<std::string_view, 2> kBefore = {"Home", "Guest"};
    constexpr std::array<std::string_view, 2> kAfter = {"Home", "Guest-5G"};
    Panel panel(normal_view());
    panel.app.view.wifi = {.scan = WifiScan::Done, .found = kBefore, .needs_password = {}};
    open_wifi(panel);
    panel.app.view.wifi.found = kAfter;
    panel.wait();
    panel.tap(kList);
    CHECK(panel.shows("Home\nGuest-5G"));
}

TEST_CASE("the typed password is not readable for long") {
    Panel panel(found_view());
    open_wifi(panel);
    panel.tap(kLetterS);
    panel.press(kNext, kUntilHiddenMs);
    panel.lift();
    CHECK(panel.shows("\u2022"));
}

TEST_CASE("the keyboard symbol does nothing") {
    Panel panel(found_view());
    open_wifi(panel);
    panel.tap(kKeyboardSymbol);
    CHECK(panel.app.stores == 0);
    CHECK(panel.shows("WiFi Settings"));
}

TEST_CASE("the field says SSID until the first names; they and the choice stay until a scan has found some") {
    constexpr std::array<std::string_view, 2> kOthers = {"Neighbour", "Caf\u00e9"};
    Panel panel(normal_view());
    open_wifi(panel);
    CHECK(panel.choices() == Texts{"SSID"});
    for (const WifiScan scan : {WifiScan::None, WifiScan::Done}) {
        panel.app.view.wifi.scan = scan;
        panel.wait();
        CHECK(panel.choices() == Texts{"SSID"});
    }
    panel.app.view.wifi.found = kNetworks;
    panel.wait();
    CHECK(panel.choices() == Texts{"Home"});
    panel.tap(kList);
    panel.tap(kSecondLine);
    for (const WifiScan scan : {WifiScan::Running, WifiScan::None, WifiScan::Done}) {
        panel.app.view.wifi = {.scan = scan, .found = {}, .needs_password = {}};
        panel.wait();
        CHECK(panel.choices() == Texts{"Caf\u00e9"});
    }
    panel.app.view.wifi = {.scan = WifiScan::Running, .found = kOthers, .needs_password = {}};
    panel.wait();
    CHECK(panel.choices() == Texts{"Caf\u00e9"});
    panel.app.view.wifi.scan = WifiScan::Done;
    panel.wait();
    CHECK(panel.choices() == Texts{"Caf\u00e9"});
}

void scan_again(Panel& panel, std::span<const std::string_view> found) {
    panel.app.view.wifi.scan = WifiScan::Running;
    panel.tap(kArrow);
    panel.app.view.wifi = {.scan = WifiScan::Done, .found = found, .needs_password = {}};
    panel.wait();
}

TEST_CASE("a new scan never changes the name in the field; the original goes to the first line (B140)") {
    constexpr std::array<std::string_view, 3> kOtherOrder = {"Neighbour", "Home", "Caf\u00e9"};
    constexpr std::array<std::string_view, 2> kWithout = {"Neighbour", "Home"};
    for (const Corrections& corrections : {Corrections(), kAsTheOriginal}) {
        const bool is_kept = corrections.network_choice_kept;
        Panel panel(found_view(), corrections);
        open_wifi(panel);
        panel.tap(kList);
        panel.tap(kSecondLine);
        panel.tap(kLetterS);
        panel.wait();
        CHECK(panel.choices() == Texts{"Caf\u00e9"});
        std::string lines;
        std::string first;
        SUBCASE("the same names") {
            scan_again(panel, kNetworks);
            first = "Home";
            lines = kAllLines;
        }
        SUBCASE("another order") {
            scan_again(panel, kOtherOrder);
            first = "Neighbour";
            lines = "Neighbour\nHome\nCaf\u00e9";
        }
        SUBCASE("not found") {
            scan_again(panel, kWithout);
            first = "Neighbour";
            lines = is_kept ? "Caf\u00e9\nNeighbour\nHome" : "Neighbour\nHome";
        }
        const std::string name = is_kept ? "Caf\u00e9" : first;
        CHECK(panel.choices() == Texts{name});
        panel.tap(kList);
        CHECK(panel.shows(lines));
        panel.tap(kList);
        panel.tap(kOk);
        CHECK(panel.app.wifi_name == name);
        CHECK(panel.app.wifi_password == "s");
    }
}

TEST_CASE("a name that was not found stays in the list until a scan after another choice") {
    constexpr std::array<std::string_view, 2> kWithout = {"Neighbour", "Home"};
    Panel panel(found_view());
    open_wifi(panel);
    panel.tap(kList);
    panel.tap(kSecondLine);
    scan_again(panel, kWithout);
    scan_again(panel, kWithout);
    const std::string lines = "Caf\u00e9\nNeighbour\nHome";
    panel.tap(kList);
    CHECK(panel.shows(lines));
    panel.tap(kSecondLine);
    panel.wait();
    CHECK(panel.choices() == Texts{"Neighbour"});
    panel.tap(kList);
    CHECK(panel.shows(lines));
    panel.tap(kList);
    scan_again(panel, kWithout);
    CHECK(panel.choices() == Texts{"Neighbour"});
    panel.tap(kList);
    CHECK(panel.shows("Neighbour\nHome"));
}

TEST_CASE("the first name found is kept as well, although nobody tapped it (B140)") {
    constexpr std::array<std::string_view, 2> kOtherOrder = {"Neighbour", "Home"};
    Panel panel(found_view());
    open_wifi(panel);
    scan_again(panel, kOtherOrder);
    CHECK(panel.choices() == Texts{"Home"});
}

TEST_CASE("as the original, the first line is chosen also if the list was open when the same names came") {
    Panel panel(found_view(), kAsTheOriginal);
    open_wifi(panel);
    panel.tap(kList);
    panel.tap(kSecondLine);
    panel.app.view.wifi.scan = WifiScan::Running;
    panel.wait();
    panel.tap(kList);
    panel.app.view.wifi.scan = WifiScan::Done;
    panel.wait();
    CHECK(panel.choices() == Texts{"Caf\u00e9"});
    panel.tap(kList);
    CHECK(panel.choices() == Texts{"Home"});
}

// The original shows freed memory then (B134).
TEST_CASE("an open list stays as it is until it is closed") {
    constexpr std::array<std::string_view, 2> kOthers = {"Neighbour", "Guest"};
    Panel panel(found_view());
    open_wifi(panel);
    panel.tap(kList);
    REQUIRE(panel.shows(kAllLines));
    panel.app.view.wifi.found = kOthers;
    panel.wait();
    CHECK(panel.shows(kAllLines));
    panel.tap(kList);
    CHECK(panel.choices() == Texts{"Home"});
    panel.tap(kList);
    CHECK(panel.shows("Home\nNeighbour\nGuest"));
}

TEST_CASE("names that cannot be a line are left out, and the list is not made again in every pass") {
    constexpr std::array<std::string_view, 5> kFound = {"", "Home", "Two\nlines", "Guest", ""};
    Panel panel(found_view(), kAsTheOriginal);  // which goes to the first line whenever the list is made
    panel.app.view.wifi.found = kFound;
    open_wifi(panel);
    panel.tap(kList);
    CHECK(panel.shows("Home\nGuest"));
    panel.tap(kSecondLine);
    panel.wait();
    CHECK(panel.choices() == Texts{"Guest"});
}

TEST_CASE("OK takes any password: none, a line break, any length") {
    constexpr int kMany = 70;
    Panel panel(found_view());
    open_wifi(panel);
    std::string password;
    SUBCASE("none") {}
    SUBCASE("a line break, and the arrow to the left") {
        panel.tap(kLetterS);
        panel.tap(kEnter);
        panel.tap(kLeft);
        panel.tap(kLetterE);
        password = "se\n";
    }
    SUBCASE("long") {
        for (int i = 0; i < kMany; ++i) {
            panel.tap(kLetterE);
        }
        password = std::string(kMany, 'e');
    }
    panel.tap(kOk);
    CHECK(panel.app.wifi_name == "Home");
    CHECK(panel.app.wifi_password == password);
    CHECK(panel.app.stores == 1);
    CHECK(panel.shows("WiFi settings updated."));
}

TEST_CASE("the password stays when the page is left") {
    Panel panel(found_view());
    open_wifi(panel);
    panel.tap(kLetterS);
    reopen_wifi(panel);
    CHECK(panel.shows("\u2022"));
    panel.tap(kLetterE);
    panel.tap(kOk);
    CHECK(panel.app.wifi_password == "se");
}

}  // namespace
