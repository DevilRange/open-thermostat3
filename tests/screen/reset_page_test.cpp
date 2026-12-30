#include <doctest/doctest.h>
#include <lovyangfx_font4/Font32rle.h>

#include <cstddef>
#include <cstdint>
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
};
const std::vector<Case> kButtons = {{141, ResetKind::Everything, "WiFi and config reset"},
                                    {207, ResetKind::Wifi, "WiFi reset"},
                                    {273, ResetKind::Settings, "Config reset"},
                                    {339, ResetKind::RestartOnly, ""}};

TEST_CASE("each button acts once when the finger is lifted, with its message on the screen already") {
    for (const Case& button : kButtons) {
        for (const std::uint32_t time_ms : {kTapMs, 2000U}) {
            CAPTURE(button.message);
            Panel panel(normal_view());
            panel.tap(kMenuButton);
            panel.tap(kNext);
            panel.tap(kResetTile);
            REQUIRE(panel.shows("Reset Settings"));
            Picture at_restart;
            panel.app.before_restart = [&] { at_restart = picture_of(panel); };
            panel.press({kButtonX, button.y}, time_ms);
            CHECK(panel.app.resets.empty());
            panel.lift();
            CHECK(panel.app.resets == std::vector<ResetKind>{button.kind});
            CHECK(at_restart == message(button.message));
        }
    }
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
