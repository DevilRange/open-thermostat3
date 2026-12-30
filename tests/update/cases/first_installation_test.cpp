// The first installation over USB: ours is written beside the vendor's version and chosen for one trial (F11).
#include <doctest/doctest.h>

#include <array>

#include "ot3/update_device/idf_slots.h"
#include "sim/power_cuts.h"
#include "sim/thermostat.h"
#include "sim/versions.h"

namespace ot3::test {
namespace {

using update::IdfSlots;

/// Which slot the vendor's version is in, whether it has an entry in the list of starts, and what ours does.
struct FirstInstallation {
    int vendors_slot = 0;
    bool has_entry = true;
    Conduct conduct = Conduct::Good;
};

TEST_CASE("first installation beside the vendor's version: power cut at every change of the flash") {
    for (const bool is_old_bootloader : {false, true}) {
        for (const FirstInstallation& first : std::to_array<FirstInstallation>({
                 {.vendors_slot = 0},
                 {.vendors_slot = 0, .has_entry = false},
                 {.vendors_slot = 1},
                 {.vendors_slot = 0, .conduct = Conduct::NoStm32},
                 {.vendors_slot = 0, .has_entry = false, .conduct = Conduct::NoWifi},
                 {.vendors_slot = 1, .conduct = Conduct::CrashLater},
             })) {
            CAPTURE(is_old_bootloader);
            CAPTURE(first.vendors_slot);
            CAPTURE(first.has_entry);
            CAPTURE(static_cast<int>(first.conduct));
            Thermostat3 thermostat;
            thermostat.unit.has_old_bootloader = is_old_bootloader;
            thermostat.conducts[kOld] = Conduct::Vendors;
            thermostat.conducts[kNew] = first.conduct;
            thermostat.place(first.vendors_slot, old_file());
            if (first.vendors_slot == 1) {
                thermostat.unit.set_running(0);
                CHECK(IdfSlots().start_other());  // it came as an update
            }
            if (first.has_entry) {
                thermostat.settle();
            }
            thermostat.unit.set_running(first.vendors_slot);
            thermostat.place(1 - first.vendors_slot, new_file());
            const int with_ours = cut_everywhere(thermostat, [](Thermostat3&) { (void)IdfSlots().start_other(); });
            CHECK((with_ours > 0) == (first.conduct == Conduct::Good));
            CHECK(thermostat.running_build() == (first.conduct == Conduct::Good ? kNew : kOld));
        }
    }
}

TEST_CASE("first installation by USB beside the vendor's version") {
    for (const bool is_good : {true, false}) {
        for (const bool has_vendors_entry : {true, false}) {
            CAPTURE(is_good);
            CAPTURE(has_vendors_entry);
            Thermostat3 thermostat;
            thermostat.conducts[kOld] = Conduct::Vendors;
            thermostat.conducts[kNew] = is_good ? Conduct::Good : Conduct::NoStm32;
            thermostat.place(0, old_file());
            if (has_vendors_entry) {
                thermostat.settle();
            }
            thermostat.unit.set_running(0);
            thermostat.place(1, new_file());
            CHECK(IdfSlots().start_other());  // what the tool does over USB
            thermostat.settle();
            CHECK(thermostat.running_build() == (is_good ? kNew : kOld));
        }
    }
}

}  // namespace
}  // namespace ot3::test
