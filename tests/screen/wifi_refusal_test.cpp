#include <doctest/doctest.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "panel.h"
#include "wifi_panel.h"

// "OK" on the WiFi page that would only lose the stored network: without a chosen network (B170, decision 62) and
// without a password for one that needs it (B171, decision 63).
namespace {

using ot3::screen::kAsTheOriginal;
using ot3::screen::View;
using ot3::screen::WifiScan;
using ot3::screen::WifiTrouble;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;
using ot3::screen_test::wifi::found_view;
using ot3::screen_test::wifi::kBackspace;
using ot3::screen_test::wifi::kLetterS;
using ot3::screen_test::wifi::kList;
using ot3::screen_test::wifi::kNetworks;
using ot3::screen_test::wifi::kOk;
using ot3::screen_test::wifi::kSecondLine;
using ot3::screen_test::wifi::kThirdLine;
using ot3::screen_test::wifi::open_wifi;
using ot3::screen_test::wifi::reopen_wifi;

using Texts = std::vector<std::string>;

constexpr const char* kNoName = "No network chosen, nothing changed";
constexpr const char* kNoPassword = "Password missing, nothing changed";
constexpr const char* kUpdated = "WiFi settings updated.";

/// The second network is open, the others need a password.
View protected_view() {
    static constexpr std::array<bool, 3> kNeedsPassword = {true, false, true};
    View view = found_view();
    view.wifi.needs_password = kNeedsPassword;
    return view;
}

void check_untouched(Panel& panel) {
    CHECK(panel.app.stores == 0);
    CHECK(panel.app.restarts == 0);
    CHECK_FALSE(panel.shows(kUpdated));
    CHECK(panel.shows("WiFi Settings"));
}

TEST_CASE("OK without a chosen network changes nothing and says so, whatever the search does (B170)") {
    Panel panel(normal_view());
    panel.app.view.network.stored_name = "Home";
    panel.app.view.wifi.trouble = WifiTrouble::NotFound;
    open_wifi(panel);
    panel.tap(kLetterS);
    for (const WifiScan scan : {WifiScan::Running, WifiScan::None, WifiScan::Done}) {
        panel.app.view.wifi.scan = scan;
        panel.tap(kOk);
        CHECK(panel.shows(kNoName));
        check_untouched(panel);
    }
    SUBCASE("names arrive: the line goes, OK stores the first one with the typed password") {
        panel.app.view.wifi.found = kNetworks;
        panel.wait();
        CHECK_FALSE(panel.shows(kNoName));
        CHECK(panel.shows("Network not found: Home"));
        panel.tap(kOk);
        CHECK(panel.app.wifi_name == "Home");
        CHECK(panel.app.wifi_password == "s");
        CHECK(panel.app.stores == 1);
        CHECK(panel.app.restarts == 1);
    }
    SUBCASE("the page is left") {
        reopen_wifi(panel);
        CHECK_FALSE(panel.shows(kNoName));
        CHECK(panel.shows("Network not found: Home"));
        check_untouched(panel);
    }
}

TEST_CASE("OK without a chosen network on a new unit, where none is stored either (B170)") {
    Panel panel(normal_view());
    panel.app.view.network.stored_name = "";
    open_wifi(panel);
    for (const WifiScan scan : {WifiScan::Running, WifiScan::None, WifiScan::Done}) {
        panel.app.view.wifi.scan = scan;
        panel.tap(kOk);
        CHECK(panel.shows(kNoName));
        check_untouched(panel);
    }
    panel.app.view.wifi.found = kNetworks;
    panel.wait();
    CHECK_FALSE(panel.shows(kNoName));
    panel.tap(kOk);
    CHECK(panel.app.wifi_name == "Home");
    CHECK(panel.app.stores == 1);
    CHECK(panel.app.restarts == 1);
}

TEST_CASE("OK without a password for a network that needs one changes nothing and says so (B171)") {
    Panel panel(protected_view());
    open_wifi(panel);
    panel.tap(kOk);
    CHECK(panel.shows(kNoPassword));
    check_untouched(panel);
    panel.tap(kOk);
    CHECK(panel.shows(kNoPassword));
    check_untouched(panel);
    SUBCASE("one letter is enough; the line does not come back by itself") {
        panel.tap(kLetterS);
        CHECK_FALSE(panel.shows(kNoPassword));
        panel.tap(kBackspace);
        CHECK_FALSE(panel.shows(kNoPassword));
        panel.tap(kLetterS);
        panel.tap(kOk);
        CHECK(panel.app.wifi_password == "s");
        CHECK(panel.app.restarts == 1);
    }
    SUBCASE("another network that needs one") {
        panel.tap(kList);
        panel.tap(kThirdLine);
        CHECK(panel.choices() == Texts{std::string(kNetworks[2])});
        CHECK_FALSE(panel.shows(kNoPassword));
        panel.tap(kOk);
        CHECK(panel.shows(kNoPassword));
        check_untouched(panel);
    }
    SUBCASE("an open network, chosen while the next search runs") {
        panel.app.view.wifi.scan = WifiScan::Running;
        panel.tap(kList);
        panel.tap(kSecondLine);
        CHECK_FALSE(panel.shows(kNoPassword));
        panel.tap(kOk);
        CHECK(panel.app.wifi_name == "Caf\u00e9");
        CHECK(panel.app.wifi_password.empty());
        CHECK(panel.app.restarts == 1);
    }
    SUBCASE("a network that the last search did not find any more: nothing is certain") {
        constexpr std::array<std::string_view, 1> kOther = {"Neighbour"};
        constexpr std::array<bool, 1> kNeedsPassword = {true};
        panel.app.view.wifi.scan = WifiScan::Running;
        panel.wait();
        panel.app.view.wifi = {.scan = WifiScan::Done, .found = kOther, .needs_password = kNeedsPassword};
        panel.wait();
        panel.tap(kOk);
        CHECK(panel.app.wifi_name == "Home");
        CHECK(panel.app.restarts == 1);
    }
    SUBCASE("the page is left") {
        reopen_wifi(panel);
        CHECK_FALSE(panel.shows(kNoPassword));
        check_untouched(panel);
    }
}

TEST_CASE("as in the original, OK stores what there is (B170, B171)") {
    std::string name;
    View view = normal_view();
    SUBCASE("no name") {}
    SUBCASE("no password") {
        view = protected_view();
        name = "Home";
    }
    Panel panel(view, kAsTheOriginal);
    panel.app.wifi_name = "before";
    panel.app.wifi_password = "before";
    open_wifi(panel);
    panel.tap(kOk);
    CHECK(panel.app.wifi_name == name);
    CHECK(panel.app.wifi_password.empty());
    CHECK(panel.app.stores == 1);
    CHECK(panel.app.restarts == 1);
    CHECK(panel.shows(kUpdated));
}

}  // namespace
