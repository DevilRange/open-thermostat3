#include <doctest/doctest.h>

#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "ot3/screen/line_text.h"
#include "panel.h"

// The target on the heating page: ring, limits, steps, and what is stored. No state of specs/vectors/05d-pages.json
// shows these rules.
namespace {

using ot3::screen::HeatingMode;
using ot3::screen::kAsTheOriginal;
using ot3::screen::temperature_text;
using ot3::screen::View;
using ot3::screen_test::heating_view;
using ot3::screen_test::kMinus;
using ot3::screen_test::kPlus;
using ot3::screen_test::kRing124Degrees;
using ot3::screen_test::kRing230Degrees;
using ot3::screen_test::kRingEnd;
using ot3::screen_test::kRingTop;
using ot3::screen_test::kTurnMs;
using ot3::screen_test::Panel;

TEST_CASE("a step beyond the limits changes nothing") {
    Panel page(heating_view(HeatingMode::Heat, 5.0F));
    page.tap(kMinus);
    CHECK(page.app.stores == 0);
    page.app.view.heating.room_target_c = 30.0F;
    page.wait();
    page.tap(kPlus);
    CHECK(page.app.stores == 0);
    page.tap(kMinus);
    CHECK(page.app.view.heating.room_target_c == 29.5F);
}

TEST_CASE("in manual mode the ring keeps the step of the room target") {
    struct Chosen {
        float step_c;
        float at_42_14;
        float at_69_62;
    };
    // Measured in the original: 05d, section 6.
    const std::vector<Chosen> measured = {
        {0.25F, 42.25F, 69.5F}, {0.5F, 42.0F, 69.5F}, {1.0F, 42.0F, 70.0F}, {2.0F, 42.0F, 70.0F}};
    for (const Chosen& chosen : measured) {
        View view = heating_view(HeatingMode::Manual);
        view.heating.room_target_step_c = chosen.step_c;
        view.heating.flow_target_max_c = 80.0F;
        Panel page(view);
        page.hold(kRing124Degrees, kTurnMs);
        CHECK(page.app.view.heating.flow_target_c == chosen.at_42_14);
        page.hold(kRing230Degrees, kTurnMs);
        CHECK(page.app.view.heating.flow_target_c == chosen.at_69_62);
    }
}

TEST_CASE("a rounded value above the limit is shown while touched, but not stored") {
    View view = heating_view(HeatingMode::Manual);
    view.heating.room_target_step_c = 2.0F;
    view.heating.flow_target_c = 40.0F;
    view.heating.flow_target_max_c = 55.0F;
    Panel page(view);
    page.press(kRingEnd, kTurnMs);
    CHECK(page.shows("56.0\u00b0C"));
    const float stored_c = page.app.view.heating.flow_target_c;  // on the way there
    CHECK(stored_c > 40.0F);
    CHECK(stored_c < 55.0F);
    page.lift();
    CHECK(page.app.view.heating.flow_target_c == stored_c);
    CHECK(page.shows(std::string(temperature_text(stored_c, 1).view())));
}

TEST_CASE("the ring reaches the highest value and not more") {
    Panel page(heating_view(HeatingMode::Heat));
    page.hold(kRingEnd, kTurnMs);
    CHECK(page.app.view.heating.room_target_c >= 29.5F);
    CHECK(page.app.view.heating.room_target_c <= 30.0F);
}

TEST_CASE("the ring rounds to a multiple of the step, halves up") {
    Panel page(heating_view(HeatingMode::Heat));
    page.app.view.heating.room_target_step_c = 0.7F;
    page.app.view.heating.room_target_c = 21.0F;
    page.wait();
    page.app.stores = 0;
    page.hold(kRingTop, kTurnMs);  // 17.5 = 25 steps of 0.7
    CHECK(page.app.view.heating.room_target_c == 17.5F);
    CHECK(page.shows("17.5\u00b0C"));
}

TEST_CASE("as in the original, showing a target rounds and limits the stored one (05d, S1)") {
    Panel page(heating_view(HeatingMode::Heat, 21.25F), kAsTheOriginal);
    CHECK(page.app.view.heating.room_target_c == 21.5F);
    CHECK(page.app.stores == 1);  // once, not in every pass
    page.app.view.heating.room_target_c = 21.2F;
    page.wait();
    CHECK(page.app.view.heating.room_target_c == 21.0F);
    page.app.view.heating.room_target_c = 21.45F;
    page.wait();
    CHECK(page.app.view.heating.room_target_c == 21.5F);
    page.app.view.heating.room_target_c = 35.0F;
    page.wait();
    CHECK(page.app.view.heating.room_target_c == 30.0F);
    page.app.view.heating.room_target_c = 1.0F;
    page.wait();
    CHECK(page.app.view.heating.room_target_c == 5.0F);
    page.app.view.heating.mode = HeatingMode::Manual;
    page.app.view.heating.flow_target_c = 70.0F;
    page.wait();
    CHECK(page.app.view.heating.flow_target_c == 56.0F);
}

TEST_CASE("as in the original, a limit that moves past the target takes the stored target along (05d, S1)") {
    Panel page(heating_view(HeatingMode::Heat), kAsTheOriginal);
    page.app.view.heating.room_target_max_c = 20.0F;
    page.wait();
    CHECK(page.app.view.heating.room_target_c == 20.0F);
    CHECK(page.shows("20.0\u00b0C"));
    page.app.view.heating.room_target_max_c = 30.0F;
    page.app.view.heating.room_target_min_c = 22.0F;
    page.wait();
    CHECK(page.app.view.heating.room_target_c == 22.0F);
    CHECK(page.shows("22.0\u00b0C"));

    page.app.view.heating.mode = HeatingMode::Manual;
    page.wait();
    page.app.view.heating.flow_target_max_c = 45.0F;
    page.wait();
    CHECK(page.app.view.heating.flow_target_c == 45.0F);
}

TEST_CASE("as in the original, a target beyond the limit is limited also if the ring stands there already (05d, S1)") {
    Panel page(heating_view(HeatingMode::Heat, 30.0F), kAsTheOriginal);
    page.app.view.heating.room_target_c = 33.0F;
    page.wait();
    CHECK(page.app.view.heating.room_target_c == 30.0F);
    CHECK(page.app.stores == 1);
    page.app.view.heating.room_target_c = 5.0F;
    page.wait();
    page.app.view.heating.room_target_c = 3.0F;
    page.wait();
    CHECK(page.app.view.heating.room_target_c == 5.0F);
    CHECK(page.app.stores == 2);
}

TEST_CASE("a target that is no number becomes the lowest one") {
    Panel page(heating_view(HeatingMode::Heat), kAsTheOriginal);
    page.app.view.heating.room_target_c = std::numeric_limits<float>::quiet_NaN();
    page.wait();
    CHECK(page.shows("5.0\u00b0C"));
    CHECK(page.app.view.heating.room_target_c == 5.0F);
    page.tap(kPlus);
    CHECK(page.app.view.heating.room_target_c == 5.5F);
}

TEST_CASE("the ring follows the finger at 720 degrees per second, not held back by the stored value") {
    Panel page(heating_view(HeatingMode::Heat));
    page.hold({110, 351}, 280);
    CHECK(page.app.view.heating.room_target_c == 5.5F);  // measured in the original
}

TEST_CASE("a finger that rests on the ring stores nothing more, and what arrives meanwhile is kept") {
    Panel page(heating_view(HeatingMode::Heat));
    page.press(kRingTop, kTurnMs);
    CHECK(page.app.view.heating.room_target_c == 17.5F);
    page.app.stores = 0;
    page.wait();
    CHECK(page.app.stores == 0);
    page.app.view.heating.room_target_c = 24.0F;
    page.wait();
    CHECK(page.rings() == std::vector<int>{1750});
    page.lift();
    CHECK(page.app.stores == 0);
    CHECK(page.app.view.heating.room_target_c == 24.0F);
    CHECK(page.rings() == std::vector<int>{2400});
    CHECK(page.shows("24.0\u00b0C"));
}

TEST_CASE("the ring gives no value outside of the limits if the mode changes under the finger") {
    Panel page(heating_view(HeatingMode::Manual));
    page.press(kRingTop, kTurnMs);
    CHECK(page.app.view.heating.flow_target_c == 33.0F);
    page.app.view.heating.mode = HeatingMode::Heat;
    page.wait();
    page.press(kRing124Degrees, kTurnMs);
    CHECK(page.app.view.heating.room_target_c == 16.5F);  // on the way from 5 to 30 now
    page.press(kRingEnd, kTurnMs);
    page.lift();
    CHECK(page.app.view.heating.room_target_c >= 29.5F);
    CHECK(page.app.view.heating.room_target_c <= 30.0F);
    CHECK(page.app.view.heating.flow_target_c == 33.0F);
}

TEST_CASE("with only one possible target the ring takes no touch") {
    Panel page(heating_view(HeatingMode::Heat));
    page.press(kRingTop, kTurnMs);
    page.app.view.heating.room_target_min_c = 20.0F;
    page.app.view.heating.room_target_max_c = 20.0F;
    page.wait();
    page.press(kRingEnd, kTurnMs);  // the finger that is already there
    page.lift();
    CHECK(page.ring_lengths() == std::vector<int>{270});
    CHECK(page.app.view.heating.room_target_c == 20.0F);
    page.app.stores = 0;
    page.hold(kRing124Degrees, kTurnMs);
    page.tap(kPlus);
    CHECK(page.app.stores == 0);
    CHECK(page.shows("20.0\u00b0C"));
    // A finger there does not hold up what comes from elsewhere.
    page.press(kRing124Degrees, kTurnMs);
    page.app.view.heating.room_target_max_c = 22.0F;
    page.app.view.heating.room_target_min_c = 22.0F;
    page.app.view.heating.room_target_c = 22.0F;
    page.wait();
    CHECK(page.shows("22.0\u00b0C"));
    page.lift();
    page.app.view.heating.room_target_min_c = 20.0F;
    page.app.view.heating.room_target_max_c = 30.0F;
    page.wait();
    page.hold(kRingTop, kTurnMs);
    CHECK(page.app.view.heating.room_target_c == 25.0F);
}

TEST_CASE("with the lowest limit above the highest one the lowest is shown, and nothing can be chosen") {
    View view = heating_view(HeatingMode::Heat);
    view.heating.room_target_min_c = 25.0F;
    view.heating.room_target_max_c = 20.0F;
    Panel page(view, kAsTheOriginal);
    CHECK(page.shows("25.0\u00b0C"));
    CHECK(page.ring_lengths() == std::vector<int>{0});
    page.hold(kRing124Degrees, kTurnMs);
    page.tap(kPlus);
    page.tap(kMinus);
    CHECK(page.app.stores == 0);
}

TEST_CASE("one decimal is shown if ten steps are a whole number of degrees") {
    for (const auto& [step_c, text] : std::vector<std::pair<float, std::string>>{
             {0.1F, "21.0\u00b0C"}, {0.3F, "21.0\u00b0C"}, {0.25F, "21.00\u00b0C"}, {0.05F, "21.00\u00b0C"}}) {
        View view = heating_view(HeatingMode::Heat, 21.0F);
        view.heating.room_target_step_c = step_c;
        CHECK_MESSAGE(Panel(view).shows(text), step_c);
    }
}

// All values of the next four cases were measured in the original.
TEST_CASE("a target at the limit is shown rounded beyond it and stays as it is") {
    View view = heating_view(HeatingMode::Manual);
    view.heating.room_target_step_c = 2.0F;
    view.heating.flow_target_max_c = 55.0F;
    Panel manual(view, kAsTheOriginal);
    manual.app.view.heating.flow_target_c = 55.0F;
    manual.wait();
    CHECK(manual.shows("56.0\u00b0C"));
    CHECK(manual.app.view.heating.flow_target_c == 55.0F);
    CHECK(manual.rings() == std::vector<int>{5500});
}

TEST_CASE("the same with a step that has decimals") {
    View view = heating_view(HeatingMode::Heat, 30.0F);
    view.heating.room_target_step_c = 0.7F;
    Panel page(view, kAsTheOriginal);
    CHECK(page.shows("30.1\u00b0C"));
    CHECK(page.app.view.heating.room_target_c == 30.0F);
    CHECK(page.rings() == std::vector<int>{3000});
}

TEST_CASE("a new step alone does not change the text") {
    View view = heating_view(HeatingMode::Manual);
    view.heating.flow_target_max_c = 55.0F;
    view.heating.flow_target_c = 55.0F;
    Panel page(view);
    CHECK(page.shows("55.0\u00b0C"));
    page.app.view.heating.room_target_step_c = 2.0F;
    page.wait();
    CHECK(page.shows("55.0\u00b0C"));
    CHECK(page.app.view.heating.flow_target_c == 55.0F);
}

TEST_CASE("the lowest value is rounded, too, once the ring has moved") {
    View view = heating_view(HeatingMode::Heat);
    view.heating.room_target_step_c = 2.0F;
    Panel page(view, kAsTheOriginal);
    page.app.view.heating.room_target_c = 5.0F;
    page.wait();
    CHECK(page.shows("6.0\u00b0C"));
    CHECK(page.app.view.heating.room_target_c == 6.0F);
    CHECK(page.rings() == std::vector<int>{600});
}

TEST_CASE("with the mode off only the shown target is rounded (05d, S1)") {
    Panel page(heating_view(HeatingMode::Off, 21.25F), kAsTheOriginal);
    CHECK(page.app.stores == 0);
    CHECK(page.shows("21.5\u00b0C"));
    CHECK(page.rings() == std::vector<int>{2125});
    page.app.view.heating.mode = HeatingMode::Heat;  // the ring stands at the value already
    page.wait();
    CHECK(page.app.stores == 0);
    CHECK(page.rings() == std::vector<int>{2125});
}

TEST_CASE("a target at the lowest value is not written after a start until it changes (05d, S2)") {
    Panel page(heating_view(HeatingMode::Heat, 5.0F), kAsTheOriginal);
    CHECK(page.shows("00.0\u00b0C"));
    page.tap(kPlus);
    CHECK(page.shows("5.5\u00b0C"));
    page.tap(kMinus);
    CHECK(page.shows("5.0\u00b0C"));
}

TEST_CASE("as in the original, a step first stores the sum, and the next refresh rounds it") {
    View view = heating_view(HeatingMode::Manual);
    view.heating.room_target_step_c = 2.0F;
    view.heating.flow_target_c = 40.0F;
    view.heating.flow_target_max_c = 60.0F;
    SUBCASE("original") {
        Panel page(view, kAsTheOriginal);
        page.tap(kPlus);
        CHECK(page.app.view.heating.flow_target_c == 42.0F);
        CHECK(page.app.stores == 2);
    }
    SUBCASE("corrected: once") {
        Panel page(view);
        page.tap(kPlus);
        CHECK(page.app.view.heating.flow_target_c == 42.0F);
        CHECK(page.app.stores == 1);
    }
}

}  // namespace
