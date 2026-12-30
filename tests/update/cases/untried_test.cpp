// A program that has never run starts only on trial, whatever way leads to it (F08, section 5).
#include <doctest/doctest.h>

#include "ot3/update_device/idf_slots.h"
#include "sim/thermostat.h"
#include "sim/versions.h"

namespace ot3::test {
namespace {

using update::SlotState;

constexpr std::array<Conduct, 5> kAllConducts = {Conduct::Good, Conduct::NoWifi, Conduct::NoStm32, Conduct::CrashLater,
                                                 Conduct::CrashAtOnce};

/// Installs the new version; the power goes at this change of the flash. False if it was over before.
[[nodiscard]] bool install_until(Thermostat3& thermostat, std::size_t change) {
    thermostat.rewind();
    thermostat.unit.flash.cut_power_at(change, Remains::Nothing);
    bool is_installed = false;
    try {
        is_installed = thermostat.install(new_file());
    } catch (const PowerCut&) {
        thermostat.kept_memory.fill(kAfterPowerCut);
        return true;
    }
    CHECK(is_installed);
    return false;
}

/// Is the new version complete in the other slot, without ever having been chosen?
[[nodiscard]] bool is_new_one_waiting() {
    update::IdfSlots slots;
    update::FileFacts facts;
    return slots.other_state() == SlotState::None && slots.read_other(facts) && facts.build.front() == kNew &&
           slots.is_other_complete();
}

/// Every moment of an update at which the new version is complete but not chosen; then the running one crashes early.
void check_crashes_beside_untried(Thermostat3& thermostat, bool gets_new) {
    int stories = 0;
    for (std::size_t change = 0; install_until(thermostat, change); ++change) {
        thermostat.settle();
        if (thermostat.running_build() != kOld || !is_new_one_waiting()) {
            continue;
        }
        ++stories;
        CAPTURE(change);
        thermostat.crash_early(5);
        CHECK(thermostat.running_build() == (gets_new ? kNew : kOld));
        CHECK(thermostat.running_state() == SlotState::Confirmed);
        if (gets_new) {
            CHECK(update::IdfSlots().other_state() == SlotState::Confirmed);  // still there to return to
            continue;
        }
        const std::size_t changes = thermostat.unit.flash.changes();
        thermostat.crash_early(12);  // never back and forth
        CHECK(thermostat.running_build() == kOld);
        CHECK(thermostat.unit.flash.changes() == changes);
    }
    CHECK(stories > 0);
}

TEST_CASE("written but not chosen, and later the running version crashes early: the new one is at most on trial") {
    for (const bool is_old_bootloader : {false, true}) {
        for (const bool was_updated_before : {false, true}) {
            for (const Conduct conduct : kAllConducts) {
                CAPTURE(is_old_bootloader);
                CAPTURE(was_updated_before);
                CAPTURE(static_cast<int>(conduct));
                Thermostat3 thermostat;
                thermostat.unit.has_old_bootloader = is_old_bootloader;
                (was_updated_before ? prepare_by_update : prepare)(thermostat);
                thermostat.conducts[kNew] = conduct;
                // Only a bootloader that has shown that it knows trials would bring the running version back, if the
                // new one crashes at once.
                const bool has_shown_trials = was_updated_before && !is_old_bootloader;
                check_crashes_beside_untried(thermostat, conduct == Conduct::Good && has_shown_trials);
            }
        }
    }
}

TEST_CASE("an update from a version that the bootloader started for want of another: the new one is on trial") {
    Thermostat3 thermostat;
    prepare(thermostat);
    const bool is_first_installed = thermostat.install(version("1.2.5", 0x25, 3000));
    CHECK(is_first_installed);
    thermostat.settle();
    REQUIRE(thermostat.running_build() == 0x25);
    std::uint8_t byte = thermostat.unit.flash.read(Unit::kSlots[1] + 1000, 1).front();
    byte ^= 1U;
    thermostat.unit.flash.place(Unit::kSlots[1] + 1000, {&byte, 1});  // damaged, but the list still names it
    thermostat.settle();
    REQUIRE(thermostat.running_build() == kOld);
    thermostat.conducts[kNew] = Conduct::NoWifi;
    thermostat.remember();
    std::size_t change = 0;
    while (install_until(thermostat, change)) {
        CAPTURE(change);
        thermostat.settle();
        CHECK(thermostat.running_build() == kOld);
        ++change;
    }
    thermostat.settle();
    CHECK(thermostat.running_build() == kOld);
    CHECK(change > 0);
}

}  // namespace
}  // namespace ot3::test
