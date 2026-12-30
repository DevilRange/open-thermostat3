#include "ot3/screen/status_line.h"

#include <doctest/doctest.h>

#include <string>

namespace {

using ot3::screen::heating_status;
using ot3::screen::HeatingMode;
using ot3::screen::View;

View without_trouble(HeatingMode mode) {
    View view;
    view.heating.mode = mode;
    view.boiler.activity = mode == HeatingMode::Off ? "off" : "idle";
    return view;
}

std::string text(const View& view) {
    return std::string(heating_status(view).text.view());
}

TEST_CASE("a trouble is shown as it is told, instead of what is done for the rooms") {
    for (const HeatingMode mode : {HeatingMode::Off, HeatingMode::Heat}) {
        View view = without_trouble(mode);
        view.system.trouble = "Boiler error 255 (service required, water over-temp)";
        CHECK(text(view) == view.system.trouble);
        CHECK(heating_status(view).is_error);
    }
}

TEST_CASE("what is done for the rooms is shown as it is told") {
    View view = without_trouble(HeatingMode::Heat);
    for (const std::string_view activity : {"off", "idle", "heating", "cooling"}) {
        view.boiler.activity = activity;
        CHECK(text(view) == activity);
        CHECK_FALSE(heating_status(view).is_error);
    }
}

}  // namespace
