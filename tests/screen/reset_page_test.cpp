#include <doctest/doctest.h>
#include <lovyangfx_font4/Font32rle.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "panel.h"

// The reset page and the message before a restart, for which the data has no pictures (specs/05d-screen-design.md,
// sections 15 and 16).
namespace {

using ot3::screen::ResetKind;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::kPanelSize;
using ot3::screen_test::kTapMs;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

using Picture = std::vector<bool>;  // lit or black

constexpr lv_point_t kNext{446, 256};
constexpr lv_point_t kResetTile{350, 366};
constexpr lv_coord_t kButtonX = 100;

// As LovyanGFX draws it: the whole width, halved and rounded down, is the way from the middle to the left end.
void draw_line(Picture& picture, std::string_view text, int top) {
    constexpr int kFirst = 32;
    int left = kPanelSize / 2;
    int width = 0;
    for (const char letter : text) {
        width += widtbl_f32[letter - kFirst];
    }
    left -= width / 2;
    for (const char letter : text) {
        const int letter_width = widtbl_f32[letter - kFirst];
        const unsigned char* run = chrtbl_f32[letter - kFirst];
        for (int pixel = 0; pixel < letter_width * chr_hgt_f32; ++run) {
            for (int end = pixel + (*run & 0x7F) + 1; pixel < end; ++pixel) {
                const int place = ((top + (pixel / letter_width)) * kPanelSize) + left + (pixel % letter_width);
                picture.at(static_cast<std::size_t>(place)) = (*run & 0x80) != 0;
            }
        }
        left += letter_width;
    }
}

Picture message(std::string_view text) {
    Picture picture(static_cast<std::size_t>(kPanelSize) * kPanelSize);
    draw_line(picture, text, 200);
    draw_line(picture, "Restarting...", 226);
    return picture;
}

// Only black and white count; any other colour is an error.
Picture picture_of(const Panel& panel) {
    Picture picture;
    int others = 0;
    for (const lv_color_t color : panel.pixels()) {
        picture.push_back(color.full == lv_color_white().full);
        others += color.full != lv_color_white().full && color.full != lv_color_black().full ? 1 : 0;
    }
    CHECK(others == 0);
    return picture;
}

struct Case {
    lv_coord_t y;
    ResetKind kind;
    std::string_view message;
    std::string text;  // of the button
};
const std::vector<Case> kErasing = {
    {141, ResetKind::Everything, "WiFi and config reset", "WiFi and config reset"},
    {207, ResetKind::Wifi, "WiFi reset", "WiFi reset"},
    {273, ResetKind::Settings, "Config reset", "Config reset"},
};
const Case kRestart = {339, ResetKind::RestartOnly, "", "Restart"};
const std::string kQuestion = "Tap again to erase";

lv_point_t place(const Case& button) {
    return {kButtonX, button.y};
}

void open_reset_page(Panel& panel) {
    panel.tap(kMenuButton);
    panel.tap(kNext);
    panel.tap(kResetTile);
    REQUIRE(panel.shows("Reset Settings"));
}

// The press does nothing yet, lifting the finger acts, with the message on the screen already.
void check_acts(Panel& panel, const Case& button, std::uint32_t time_ms) {
    Picture at_restart;
    panel.app.before_restart = [&] { at_restart = picture_of(panel); };
    panel.press(place(button), time_ms);
    CHECK(panel.app.resets.empty());
    panel.lift();
    CHECK(panel.app.resets == std::vector<ResetKind>{button.kind});
    CHECK(at_restart == message(button.message));
}

TEST_CASE(
    "as in the original each button acts once when the finger is lifted, with its message on the screen already") {
    std::vector<Case> buttons = kErasing;
    buttons.push_back(kRestart);
    for (const Case& button : buttons) {
        for (const std::uint32_t time_ms : {kTapMs, 2000U}) {
            CAPTURE(button.message);
            Panel panel(normal_view(), ot3::screen::kAsTheOriginal);
            open_reset_page(panel);
            CHECK(panel.shows("Reset"));
            check_acts(panel, button, time_ms);
        }
    }
}

TEST_CASE("the button that only restarts says so and needs one tap") {
    Panel panel(normal_view());
    open_reset_page(panel);
    CHECK(panel.shows(kRestart.text));
    CHECK_FALSE(panel.shows("Reset"));
    check_acts(panel, kRestart, kTapMs);
}

TEST_CASE("a button that erases asks at the first tap and acts at the second") {
    for (const Case& button : kErasing) {
        for (const std::uint32_t time_ms : {kTapMs, 2000U}) {
            CAPTURE(button.message);
            Panel panel(normal_view());
            open_reset_page(panel);
            panel.hold(place(button), time_ms);
            CHECK(panel.app.resets.empty());
            CHECK(panel.shows(kQuestion));
            CHECK_FALSE(panel.shows(button.text));
            panel.wait();
            check_acts(panel, button, time_ms);
        }
    }
}

TEST_CASE("with settings that cannot be opened every question names Wi-Fi and all settings (B144)") {
    for (const Case& button : kErasing) {
        CAPTURE(button.message);
        ot3::screen::View view = normal_view();
        view.system.settings_are_closed = true;
        Panel panel(view);
        open_reset_page(panel);
        panel.tap(place(button));
        CHECK(panel.app.resets.empty());
        CHECK(panel.shows("Tap again to erase WiFi and all settings"));
        CHECK_FALSE(panel.shows(kQuestion));
    }
}

TEST_CASE("a bouncing touch is no answer to the question") {
    constexpr std::uint32_t kGapMs = 80;
    Panel panel(normal_view());
    open_reset_page(panel);
    const lv_point_t button = place(kErasing.front());
    panel.press(button, kTapMs);
    panel.lift(kGapMs);
    panel.press(button, kGapMs);
    panel.lift(kGapMs);
    CHECK(panel.app.resets.empty());
    CHECK(panel.shows(kQuestion));

    // Also when the finger then stays for longer than the shortest time.
    panel.press(button, 2000);
    panel.lift();
    CHECK(panel.app.resets.empty());
    CHECK(panel.shows(kQuestion));

    panel.tap(button);
    CHECK(panel.app.resets == std::vector<ResetKind>{ResetKind::Everything});
}

TEST_CASE("without a second tap within 5 s the button has its own text again, and the next tap asks") {
    Panel panel(normal_view());
    open_reset_page(panel);
    const Case& wifi = kErasing.at(1);
    panel.tap(place(wifi));
    panel.wait(4000);
    CHECK(panel.shows(kQuestion));
    panel.wait(1000);
    CHECK_FALSE(panel.shows(kQuestion));
    CHECK(panel.shows(wifi.text));

    panel.tap(place(wifi));
    CHECK(panel.shows(kQuestion));
    // Pressed in time, lifted too late: that asks once more.
    panel.wait(4000);
    panel.hold(place(wifi), 1500);
    CHECK(panel.app.resets.empty());
    CHECK(panel.shows(kQuestion));
}

TEST_CASE("the question is forgotten when the page is left, another button is tapped or the light goes down") {
    Panel panel(normal_view());
    open_reset_page(panel);
    const Case& everything = kErasing.at(0);
    const Case& settings = kErasing.at(2);
    panel.tap(place(everything));
    REQUIRE(panel.shows(kQuestion));
    open_reset_page(panel);
    CHECK_FALSE(panel.shows(kQuestion));

    panel.tap(place(everything));
    panel.wait();
    panel.tap(place(settings));
    CHECK(panel.app.resets.empty());
    CHECK(panel.shows(everything.text));
    CHECK_FALSE(panel.shows(settings.text));
    panel.wait();
    panel.tap(place(everything));
    CHECK(panel.app.resets.empty());
    CHECK_FALSE(panel.shows(everything.text));

    panel.light_goes_down();
    CHECK(panel.shows(everything.text));
    panel.wait();
    panel.tap(place(everything));
    CHECK(panel.app.resets.empty());
    CHECK(panel.shows(kQuestion));
}

TEST_CASE("a message is drawn at once and covers everything for good, touches too") {
    Panel panel(normal_view());
    constexpr std::string_view kAllLetters = " !\"#$%&'()*+,-./0123456789:;<=>";
    panel.show_message(kAllLetters);
    CHECK(picture_of(panel) == message(kAllLetters));
    panel.tap(ot3::screen_test::kPlus);
    panel.tap(kMenuButton);
    CHECK(panel.app.stores == 0);
    CHECK(picture_of(panel) == message(kAllLetters));
}

TEST_CASE("every letter of the message looks as in the original") {
    for (const std::string_view letters :
         {"?@ABCDEFGHIJKLMNOPQRS", "TUVWXYZ[\\]^_`abcdefghij", "klmnopqrstuvwxyz{|}~"}) {
        Panel panel(normal_view());
        panel.show_message(letters);
        CHECK(picture_of(panel) == message(letters));
    }
}

}  // namespace
