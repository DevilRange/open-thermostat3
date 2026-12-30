#include <doctest/doctest.h>

#include <utility>
#include <vector>

#include "panel.h"

// Rules of the heating page that no state of specs/vectors/05d-pages.json shows.
namespace {

using ot3::screen::HeatingMode;
using ot3::screen::kAsTheOriginal;
using ot3::screen_test::heating_view;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::kMinus;
using ot3::screen_test::kPlus;
using ot3::screen_test::kRingTop;
using ot3::screen_test::kTurnMs;
using ot3::screen_test::Panel;

TEST_CASE("the first repeat of a long press comes after 560 ms, the next every 120 ms, the release counts once more") {
    const std::vector<std::pair<std::uint32_t, int>> steps_after = {{400, 1}, {560, 1}, {600, 2},
                                                                    {680, 2}, {720, 3}, {1000, 5}};
    for (const auto& [time_ms, steps] : steps_after) {
        const float change_c = 0.5F * static_cast<float>(steps);
        Panel page(heating_view(HeatingMode::Heat, 10.0F), kAsTheOriginal);
        page.hold(kPlus, time_ms);
        CHECK_MESSAGE(page.app.view.heating.room_target_c == 10.0F + change_c, time_ms);
        CHECK(page.app.stores == steps);
        page.hold(kMinus, time_ms);
        CHECK_MESSAGE(page.app.view.heating.room_target_c == 10.0F, time_ms);
        CHECK(page.app.stores == 2 * steps);
    }
}

TEST_CASE("cooling has the same target as heating") {
    Panel page(heating_view(HeatingMode::Cool));
    page.tap(kPlus);
    CHECK(page.app.view.heating.room_target_c == 22.0F);
    page.hold(kRingTop, kTurnMs);
    CHECK(page.app.view.heating.room_target_c == 17.5F);
    CHECK(page.app.view.heating.flow_target_c == 50.0F);
}

TEST_CASE("manual mode sets the flow temperature in steps of 1 from 10 to CH max") {
    Panel page(heating_view(HeatingMode::Manual));
    CHECK(page.shows("45.0\u00b0C"));
    page.tap(kPlus);
    CHECK(page.app.view.heating.flow_target_c == 51.0F);
    page.tap(kMinus);
    page.tap(kMinus);
    CHECK(page.app.view.heating.flow_target_c == 49.0F);
    page.hold(kRingTop, kTurnMs);
    CHECK(page.app.view.heating.flow_target_c == 33.0F);  // the middle of 10 to 56
    page.app.view.heating.flow_target_c = 56.0F;
    page.wait();
    page.app.stores = 0;
    page.tap(kPlus);
    CHECK(page.app.stores == 0);
    CHECK(page.app.view.heating.room_target_c == 21.5F);
}

TEST_CASE("the ring returns to the target when the mode is off") {
    Panel page(heating_view(HeatingMode::Off));
    page.tap(kRingTop);
    page.tap(kMinus);
    CHECK(page.app.stores == 0);
    CHECK(page.shows("21.5\u00b0C"));
}

TEST_CASE("every mode button stores its mode") {
    Panel page(heating_view(HeatingMode::Heat));
    page.app.view.boiler.can_cool = true;
    page.wait();
    const std::vector<std::pair<lv_coord_t, HeatingMode>> buttons = {
        {206, HeatingMode::Cool}, {274, HeatingMode::Manual}, {342, HeatingMode::Off}, {138, HeatingMode::Heat}};
    for (const auto& [x, mode] : buttons) {
        page.tap({x, 386});
        CHECK(page.app.view.heating.mode == mode);
    }
}

TEST_CASE("the snowflake stays while cooling is on, also if the boiler does not offer it any more") {
    Panel page(heating_view(HeatingMode::Cool));
    page.tap({206, 386});  // with four buttons the snowflake, with three a gap
    page.tap({274, 386});
    CHECK(page.app.view.heating.mode == HeatingMode::Manual);
    page.tap({342, 386});  // back to three buttons: nothing here any more
    CHECK(page.app.view.heating.mode == HeatingMode::Manual);
}

TEST_CASE("the menu button leaves the heating page; it is not refreshed any more") {
    Panel page(heating_view(HeatingMode::Heat));
    REQUIRE(page.shows("idle"));
    page.tap(kMenuButton);
    CHECK_FALSE(page.shows("idle"));
    page.app.view.heating.room_target_c = 21.25F;
    page.tap(kPlus);
    CHECK(page.app.stores == 0);
}

}  // namespace
