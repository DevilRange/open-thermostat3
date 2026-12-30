// The power cut at every change of the flash that a story makes.
#pragma once

#include <doctest/doctest.h>

#include <array>
#include <functional>

#include "sim/thermostat.h"
#include "sim/versions.h"

namespace ot3::test {

inline constexpr std::array<Remains, 3> kAllRemains = {Remains::Nothing, Remains::Half, Remains::Garbage};

/// What must hold once a version runs steadily: it is confirmed (the vendor's may have no good entry in the list), the
/// record tells the truth, and nothing changes at further starts.
inline void check_steady(Thermostat3& thermostat) {
    const std::uint8_t build = thermostat.running_build();
    const auto known = thermostat.conducts.find(build);
    const bool is_vendors = known != thermostat.conducts.end() && known->second == Conduct::Vendors;
    CHECK((is_vendors || thermostat.running_state() == update::SlotState::Confirmed));
    if (thermostat.last.has_value()) {
        const bool is_running = thermostat.last->build.front() == build;
        CHECK(thermostat.last->outcome == (is_running ? update::Outcome::Confirmed : update::Outcome::Returned));
        CHECK((thermostat.last->reason == update::ReturnReason::None) == is_running);
    }
    const std::size_t changes = thermostat.unit.flash.changes();
    thermostat.settle();
    thermostat.settle();
    CHECK(thermostat.running_build() == build);
    CHECK(thermostat.unit.flash.changes() == changes);
}

using Story = std::function<void(Thermostat3&)>;

/// Tells the story once for each change of the flash that it makes, and cuts the power there.
/// Returns how many of these ends had the new version running.
inline int cut_everywhere(Thermostat3& thermostat, const Story& story) {
    thermostat.remember();
    thermostat.rewind();
    story(thermostat);
    thermostat.settle();
    const std::size_t changes = thermostat.unit.flash.changes();
    int with_new = 0;
    for (std::size_t change = 0; change < changes; ++change) {
        for (const Remains remains : kAllRemains) {
            CAPTURE(change);
            CAPTURE(static_cast<int>(remains));
            thermostat.rewind();
            thermostat.unit.flash.cut_power_at(change, remains);
            try {
                story(thermostat);
            } catch (const PowerCut&) {
                thermostat.kept_memory.fill(kAfterPowerCut);
            }
            thermostat.settle();
            check_steady(thermostat);
            with_new += thermostat.running_build() == kNew ? 1 : 0;
        }
    }
    thermostat.rewind();
    story(thermostat);
    thermostat.settle();
    return with_new;
}

}  // namespace ot3::test
