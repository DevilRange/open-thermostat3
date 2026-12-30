#include "ot3/heating_action.h"

namespace ot3 {

namespace {

/// Kept apart, because each comparison needs much of the stack in the builds that look for memory faults.
[[gnu::noinline]] bool is_same(std::string_view mode, std::string_view name) {
    return mode == name;
}

}  // namespace

std::string_view heating_action(std::string_view mode, const link::BoilerModel& boiler, const LinkNow& now) {
    const bool cools = is_same(mode, "cool");
    if (!cools && !is_same(mode, "heat") && !is_same(mode, "manual")) {
        return "off";
    }
    if (now.boiler_lost) {
        return "";
    }
    if (cools) {
        return boiler.cooling_active || now.cooling_requested ? "cooling" : "idle";
    }
    return boiler.ch_active && boiler.flame ? "heating" : "idle";
}

std::string_view hot_water_action(std::string_view mode, const link::BoilerModel& boiler, const LinkNow& now) {
    if (!is_same(mode, "water")) {
        return "off";
    }
    if (now.boiler_lost) {
        return "";
    }
    return boiler.dhw_active ? "heating" : "idle";
}

}  // namespace ot3
