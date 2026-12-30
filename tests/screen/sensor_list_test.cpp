#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "sensor_panel.h"

// The list of the sensor page: which addresses it has, what the field shows and what is stored.
namespace {

using ot3::screen::Corrections;
using ot3::screen::kAsTheOriginal;
using ot3::screen_test::bluetooth_view;
using ot3::screen_test::is_same_picture;
using ot3::screen_test::kAllLines;
using ot3::screen_test::kArrow;
using ot3::screen_test::kBluetooth;
using ot3::screen_test::kBuiltIn;
using ot3::screen_test::kFirstLine;
using ot3::screen_test::kList;
using ot3::screen_test::kLowerEdge;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::kNothing;
using ot3::screen_test::kSecondLine;
using ot3::screen_test::kThirdLine;
using ot3::screen_test::open_sensor;
using ot3::screen_test::Panel;

using Texts = std::vector<std::string>;

// Of the last three lines of the open list, counted from 0.
std::vector<int> marked_lines(const Panel& panel) {
    constexpr lv_coord_t kBesideTheText = 370;
    constexpr std::uint32_t kMark = 0x2095F6;
    std::vector<int> marked;
    int line = 0;
    for (const lv_point_t place : {kFirstLine, kSecondLine, kThirdLine}) {
        const auto pixel = static_cast<std::size_t>((place.y * LV_HOR_RES) + kBesideTheText);
        if (panel.pixels().at(pixel).full == lv_color_hex(kMark).full) {
            marked.push_back(line);
        }
        ++line;
    }
    return marked;
}

TEST_CASE("corrected, an address is stored when it is tapped, and only then (B67, B132)") {
    Panel panel(bluetooth_view());
    open_sensor(panel);
    CHECK(panel.choices() == Texts{"Choose a sensor"});
    SUBCASE("nothing tapped") {
        panel.tap(kList);
        panel.tap(kNothing);
        panel.tap(kMenuButton);
        CHECK(panel.app.stores == 0);
    }
    SUBCASE("first line") {
        panel.tap(kList);
        panel.tap(kFirstLine);
        CHECK(panel.app.bluetooth_address == "a4:c1:38:12:34:56");
        CHECK(panel.choices() == Texts{"a4:c1:38:12:34:56"});
        CHECK(panel.app.stores == 1);
    }
    SUBCASE("third line") {
        panel.tap(kList);
        panel.tap(kThirdLine);
        CHECK(panel.app.bluetooth_address == "a4:c1:38:00:11:22");
        CHECK(panel.choices() == Texts{"a4:c1:38:00:11:22"});
        panel.tap(kMenuButton);
        CHECK(panel.app.stores == 1);
    }
}

TEST_CASE("corrected, the field shows the stored address, whatever a scan finds and in which order (B132)") {
    constexpr std::array<std::string_view, 3> kOthers = {"a4:c1:38:77:77:77", "a4:c1:38:88:88:88", "a4:c1:38:00:11:22"};
    Panel panel(bluetooth_view());
    open_sensor(panel);
    panel.tap(kList);
    panel.tap(kThirdLine);
    const Texts stored = {"a4:c1:38:00:11:22"};
    panel.app.view.bluetooth.found = {};
    panel.tap(kArrow);
    CHECK(panel.choices() == stored);
    panel.app.view.bluetooth.found = kOthers;
    panel.wait();
    CHECK(panel.choices() == stored);
    panel.app.view.bluetooth.stored_address = "a4:c1:38:88:88:88";  // from the web page
    panel.wait();
    CHECK(panel.choices() == Texts{"a4:c1:38:88:88:88"});
    panel.app.view.bluetooth.stored_address = {};
    panel.wait();
    CHECK(panel.choices() == Texts{"Choose a sensor"});
    panel.tap(kMenuButton);
    CHECK(panel.app.stores == 1);
}

TEST_CASE("corrected, a stored address from elsewhere is drawn at once and marked in the list when that opens again") {
    Panel panel(bluetooth_view());
    open_sensor(panel);
    panel.tap(kList);
    panel.wait();
    CHECK(marked_lines(panel).empty());
    panel.tap(kNothing);
    const std::vector<lv_color_t> before = panel.pixels();
    panel.app.view.bluetooth.stored_address = "a4:c1:38:12:34:56";
    panel.wait();
    CHECK_FALSE(is_same_picture(before, panel.pixels()));
    panel.tap(kList);
    panel.wait();
    CHECK(marked_lines(panel) == std::vector<int>{0});
    panel.app.view.bluetooth.stored_address = "a4:c1:38:00:11:22";
    panel.wait();
    CHECK(marked_lines(panel) == std::vector<int>{0});
    panel.tap(kNothing);
    panel.tap(kList);
    panel.wait();
    CHECK(marked_lines(panel) == std::vector<int>{2});
    panel.tap(kNothing);
    constexpr std::array<std::string_view, 1> kFourth = {"a4:c1:38:77:77:77"};
    panel.app.view.bluetooth.found = kFourth;
    panel.wait();
    panel.tap(kList);
    panel.wait();
    CHECK(marked_lines(panel) == std::vector<int>{1});
}

TEST_CASE("addresses found before the page starts its own scan are not in the list") {
    Panel panel(bluetooth_view("a4:c1:38:ab:cd:ef"));
    panel.app.forgets_addresses = true;
    open_sensor(panel);
    panel.tap(kList);
    CHECK(panel.shows("a4:c1:38:ab:cd:ef"));
}

TEST_CASE("an empty line is never stored") {
    for (const Corrections& corrections : {Corrections(), kAsTheOriginal}) {
        Panel panel(bluetooth_view(), corrections);
        panel.app.view.bluetooth.found = {};
        open_sensor(panel);
        panel.tap(kList);
        panel.tap(kThirdLine);
        panel.tap(kMenuButton);
        CHECK(panel.app.stores == 0);
    }
}

TEST_CASE("a stored text that is no line of a list is left out, so the list does not grow with every pass") {
    constexpr std::size_t kLongerThanALabel = 300;
    for (const std::string& stored : {std::string(kLongerThanALabel, 'a'), std::string("a4:c1\n38")}) {
        Panel panel(bluetooth_view(stored));
        open_sensor(panel);
        panel.tap(kList);
        CHECK(panel.shows(kAllLines));
    }
}

TEST_CASE("the stored address is the first line, also if it was not found or nothing was") {
    Panel panel(bluetooth_view("a4:c1:38:99:99:99"), kAsTheOriginal);
    open_sensor(panel);
    panel.tap(kList);
    CHECK(panel.shows("a4:c1:38:99:99:99\n" + kAllLines));
    panel.tap(kNothing);
    panel.app.view.bluetooth.found = {};
    panel.app.view.bluetooth.is_scanning = true;
    panel.wait();
    CHECK(panel.choices() == Texts{"a4:c1:38:99:99:99"});
    panel.tap(kMenuButton);
    CHECK(panel.app.bluetooth_address == "a4:c1:38:99:99:99");
}

TEST_CASE("a choice survives a scan and a change of the source, but is stored only with Bluetooth as the source") {
    Panel panel(bluetooth_view("a4:c1:38:12:34:56"), kAsTheOriginal);
    open_sensor(panel);
    panel.tap(kList);
    panel.tap(kThirdLine);
    const std::vector<std::string> choice = {"a4:c1:38:00:11:22"};
    CHECK(panel.choices() == choice);
    panel.app.view.bluetooth.is_scanning = true;
    panel.wait();
    CHECK(panel.choices() == choice);
    panel.app.view.bluetooth.is_scanning = false;
    panel.tap(kBuiltIn);
    CHECK(panel.choices().empty());
    panel.app.stores = 0;
    SUBCASE("other source") {
        panel.tap(kMenuButton);
        CHECK(panel.app.stores == 0);
    }
    SUBCASE("back again") {
        panel.tap(kBluetooth);
        CHECK(panel.choices() == choice);
        panel.tap(kMenuButton);
        CHECK(panel.app.bluetooth_address == choice.front());
    }
}

TEST_CASE("the list only grows: a choice stays over a scan, whatever that finds") {
    constexpr std::array<std::string_view, 2> kOthers = {"a4:c1:38:00:11:22", "a4:c1:38:66:66:66"};
    Panel panel(bluetooth_view("a4:c1:38:12:34:56"), kAsTheOriginal);
    open_sensor(panel);
    panel.tap(kList);
    panel.tap(kThirdLine);
    const std::vector<std::string> choice = {"a4:c1:38:00:11:22"};
    panel.app.view.bluetooth.found = {};
    panel.app.view.bluetooth.is_scanning = true;
    panel.wait();
    CHECK(panel.choices() == choice);
    std::string lines = kAllLines;
    SUBCASE("others") {
        panel.app.view.bluetooth.found = kOthers;
        lines += "\na4:c1:38:66:66:66";
    }
    SUBCASE("nothing") {}
    SUBCASE("another address is stored from outside") {
        panel.app.view.bluetooth.stored_address = "a4:c1:38:99:99:99";
        lines += "\na4:c1:38:99:99:99";
    }
    panel.app.view.bluetooth.is_scanning = false;
    panel.wait();
    CHECK(panel.choices() == choice);
    panel.tap(kList);
    CHECK(panel.shows(lines));
    panel.tap(kNothing);
    panel.tap(kMenuButton);
    CHECK(panel.app.bluetooth_address == choice.front());
}

TEST_CASE("addresses that begin or end alike are different ones") {
    constexpr std::array<std::string_view, 4> kAlike = {"aa:bb", "aa:b", "a:bb", "aa:bb"};
    Panel panel(bluetooth_view());
    panel.app.view.bluetooth.found = kAlike;
    open_sensor(panel);
    panel.tap(kList);
    CHECK(panel.shows("aa:bb\naa:b\na:bb"));
}

TEST_CASE("the closed list never points to lines that were freed, however often it grows") {
    constexpr int kMany = 40;
    Panel panel(bluetooth_view());
    open_sensor(panel);
    panel.tap(kList);
    panel.tap(kNothing);
    std::string lines = kAllLines;
    for (int i = 0; i < kMany; ++i) {
        const std::string address = "a4:c1:38:77:77:" + std::to_string(i + 10);
        const std::array<std::string_view, 1> found = {address};
        panel.app.view.bluetooth.found = found;
        panel.wait();
        lines += "\n" + address;
        const lv_obj_t* list = lv_obj_get_child(lv_scr_act(), -1);
        REQUIRE(lv_obj_check_type(list, &lv_dropdownlist_class));
        CHECK(std::string(lv_label_get_text(lv_obj_get_child(list, 0))) == lines);
        panel.app.view.bluetooth.found = {};
    }
}

// Two differences from the original, where the open list shows freed memory or gets a fourth line without a text
// (B134).
TEST_CASE("an open list stays as it is until it is closed; its lower edge belongs to the last line") {
    constexpr std::array<std::string_view, 1> kNew = {"a4:c1:38:77:77:77"};
    Panel panel(bluetooth_view());
    open_sensor(panel);
    panel.tap(kList);
    panel.app.view.bluetooth.found = kNew;
    panel.wait();
    CHECK(panel.shows(kAllLines));
    panel.tap(kLowerEdge);
    CHECK(panel.app.bluetooth_address == "a4:c1:38:00:11:22");
    panel.tap(kList);
    CHECK(panel.shows(kAllLines + "\na4:c1:38:77:77:77"));
}

}  // namespace
