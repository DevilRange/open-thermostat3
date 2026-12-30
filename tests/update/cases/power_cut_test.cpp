// Whatever happens during an update, a version starts that is complete and heats (F08, sections 5, 10 and 15).
#include <doctest/doctest.h>

#include "sim/power_cuts.h"
#include "sim/thermostat.h"
#include "sim/versions.h"

namespace ot3::test {
namespace {

using update::Outcome;
using update::ReturnReason;
using update::SlotState;

// A power cut must get through to the test. CHECK() would catch it, so the results are looked at afterwards.
void install_new(Thermostat3& thermostat) {
    const bool is_installed = thermostat.install(new_file());
    CHECK(is_installed);
}

TEST_CASE("update: the new version runs, and still does after further starts") {
    for (const bool is_old_bootloader : {false, true}) {
        Thermostat3 thermostat;
        thermostat.unit.has_old_bootloader = is_old_bootloader;
        prepare(thermostat);
        install_new(thermostat);
        CHECK(thermostat.running_build() == kOld);
        thermostat.settle();
        CHECK(thermostat.running_build() == kNew);
        CHECK(thermostat.starts == 1);
        REQUIRE(thermostat.last.has_value());
        CHECK(thermostat.last->from.view() == "1.2.0");
        CHECK(thermostat.last->to.view() == "1.3.0");
        check_steady(thermostat);
    }
}

TEST_CASE("update: power cut at every change of the flash, new version good") {
    for (const bool is_old_bootloader : {false, true}) {
        Thermostat3 thermostat;
        thermostat.unit.has_old_bootloader = is_old_bootloader;
        prepare(thermostat);
        const int with_new = cut_everywhere(thermostat, install_new);
        CHECK(with_new > 0);
        CHECK(thermostat.running_build() == kNew);
    }
}

struct Failure {
    Conduct conduct;
    ReturnReason reason;
    int starts;             ///< until the old version runs again
    int starts_old_loader;  ///< the same with a bootloader that knows no trial
};
constexpr std::array<Failure, 6> kFailures = {{
    {.conduct = Conduct::CrashLater, .reason = ReturnReason::Crash, .starts = 2, .starts_old_loader = 5},
    {.conduct = Conduct::NoStm32, .reason = ReturnReason::Stm32, .starts = 2, .starts_old_loader = 2},
    {.conduct = Conduct::NoWifi, .reason = ReturnReason::Wifi, .starts = 2, .starts_old_loader = 2},
    {.conduct = Conduct::NoWeb, .reason = ReturnReason::Web, .starts = 2, .starts_old_loader = 2},
    {.conduct = Conduct::OwnerGoesBack, .reason = ReturnReason::User, .starts = 2, .starts_old_loader = 2},
    {.conduct = Conduct::OwnerRestarts, .reason = ReturnReason::User, .starts = 2, .starts_old_loader = 2},
}};

TEST_CASE("update: a version that does not work is left, power cut at every change") {
    for (const Failure& failure : kFailures) {
        for (const bool is_old_bootloader : {false, true}) {
            CAPTURE(static_cast<int>(failure.conduct));
            CAPTURE(is_old_bootloader);
            Thermostat3 thermostat;
            thermostat.unit.has_old_bootloader = is_old_bootloader;
            thermostat.conducts[kNew] = failure.conduct;
            prepare(thermostat);
            const int with_new = cut_everywhere(thermostat, install_new);
            CHECK(with_new == 0);
            CHECK(thermostat.running_build() == kOld);
            CHECK(thermostat.starts == (is_old_bootloader ? failure.starts_old_loader : failure.starts));
            REQUIRE(thermostat.last.has_value());
            CHECK(thermostat.last->reason == failure.reason);
            CHECK(thermostat.last->to.view() == "1.3.0");
            check_steady(thermostat);
        }
    }
}

/// What is left of the old version while the new one is on trial.
enum class Damage : std::uint8_t { Erased, OneBit };

void damage_old(Thermostat3& thermostat, Damage damage) {
    File content = old_file();
    if (damage == Damage::Erased) {
        std::ranges::fill(content, std::uint8_t{0xFF});
    } else {
        content[content.size() / 2] ^= 1;
    }
    thermostat.place(0, content);
}

/// The new version runs on, and the record says why it should not.
void check_kept(Thermostat3& thermostat, ReturnReason reason, bool may_be_cut_off) {
    CHECK(thermostat.running_build() == kNew);
    REQUIRE(thermostat.last.has_value());
    CHECK(thermostat.last->outcome == Outcome::Kept);
    CHECK((thermostat.last->reason == reason || (may_be_cut_off && thermostat.last->reason == ReturnReason::Crash)));
    CHECK(thermostat.last->is_seen == (thermostat.last->reason == ReturnReason::User));
    const std::size_t changes = thermostat.unit.flash.changes();
    thermostat.settle();
    thermostat.settle();
    CHECK(thermostat.running_build() == kNew);
    CHECK(thermostat.unit.flash.changes() == changes);
}

TEST_CASE("update: nothing to return to when the trial ends, power cut at every change") {
    for (const Damage damage : {Damage::Erased, Damage::OneBit}) {
        for (const Failure& failure : kFailures) {
            for (const bool is_old_bootloader : {false, true}) {
                CAPTURE(static_cast<int>(damage));
                CAPTURE(static_cast<int>(failure.conduct));
                CAPTURE(is_old_bootloader);
                Thermostat3 thermostat;
                thermostat.unit.has_old_bootloader = is_old_bootloader;
                thermostat.conducts[kNew] = failure.conduct;
                prepare(thermostat);
                install_new(thermostat);
                damage_old(thermostat, damage);
                thermostat.remember();
                thermostat.rewind();
                thermostat.settle();
                const std::size_t changes = thermostat.unit.flash.changes();
                CHECK(changes > 0);
                check_kept(thermostat, failure.reason, false);
                for (std::size_t change = 0; change < changes; ++change) {
                    for (const Remains remains : kAllRemains) {
                        CAPTURE(change);
                        CAPTURE(static_cast<int>(remains));
                        thermostat.rewind();
                        thermostat.unit.flash.cut_power_at(change, remains);
                        thermostat.settle();
                        check_kept(thermostat, failure.reason, true);
                    }
                }
            }
        }
    }
}

TEST_CASE("update: a version that crashes before anything else") {
    Thermostat3 thermostat;
    thermostat.conducts[kNew] = Conduct::CrashAtOnce;
    prepare(thermostat);
    const int with_new = cut_everywhere(thermostat, install_new);
    CHECK(with_new == 0);
    REQUIRE(thermostat.last.has_value());
    CHECK(thermostat.last->reason == ReturnReason::Crash);
}

TEST_CASE("update: two power cuts") {
    Thermostat3 thermostat;
    prepare(thermostat);
    install_new(thermostat);
    const std::size_t written = thermostat.unit.flash.changes();
    thermostat.settle();
    const std::size_t all = thermostat.unit.flash.changes();
    for (std::size_t first = written - 4; first < all; ++first) {
        for (std::size_t second = 0; second < 12; ++second) {
            for (const Remains remains : kAllRemains) {
                CAPTURE(first);
                CAPTURE(second);
                CAPTURE(static_cast<int>(remains));
                thermostat.rewind();
                thermostat.unit.flash.cut_power_at(first, remains);
                try {
                    install_new(thermostat);
                    (void)thermostat.start(false);
                } catch (const PowerCut&) {
                    thermostat.kept_memory.fill(kAfterPowerCut);
                }
                thermostat.unit.flash.cut_power_at(second, remains);
                thermostat.settle();
                thermostat.unit.flash.repair();
                check_steady(thermostat);
            }
        }
    }
}

TEST_CASE("update: the flash refuses every change from one on") {
    Thermostat3 thermostat;
    prepare(thermostat);
    install_new(thermostat);
    thermostat.settle();
    const std::size_t changes = thermostat.unit.flash.changes();
    for (std::size_t change = 0; change < changes; ++change) {
        CAPTURE(change);
        thermostat.rewind();
        thermostat.unit.flash.break_at(change);
        (void)thermostat.install(new_file());
        for (int i = 0; i < 5; ++i) {
            (void)thermostat.start(false);  // checks that something starts
        }
    }
}

TEST_CASE("going back: power cut at every change, and forth again") {
    Thermostat3 thermostat;
    prepare(thermostat);
    install_new(thermostat);
    thermostat.settle();
    const Story back = [](Thermostat3& unit) {
        const bool is_chosen = unit.go_back();
        CHECK(is_chosen);
    };
    const int kept_new = cut_everywhere(thermostat, back);
    CHECK(kept_new > 0);
    CHECK(thermostat.running_build() == kOld);
    REQUIRE(thermostat.last.has_value());
    CHECK(thermostat.last->to.view() == "1.2.0");
    check_steady(thermostat);
    const int got_new = cut_everywhere(thermostat, back);
    CHECK(got_new > 0);
    CHECK(thermostat.running_build() == kNew);
}

TEST_CASE("five crashes after the confirmation: back once, power cut at every change") {
    Thermostat3 thermostat;
    prepare(thermostat);
    install_new(thermostat);
    thermostat.settle();
    (void)cut_everywhere(thermostat, [](Thermostat3& unit) { unit.crash_early(4); });
    CHECK(thermostat.running_build() == kNew);
    thermostat.rewind();
    const int kept_new = cut_everywhere(thermostat, [](Thermostat3& unit) { unit.crash_early(5); });
    CHECK(kept_new > 0);
    CHECK(thermostat.running_build() == kOld);
    REQUIRE(thermostat.last.has_value());
    CHECK(thermostat.last->reason == ReturnReason::Restarts);
    CHECK_FALSE(thermostat.go_back());  // not to a version that was left this way
    thermostat.crash_early(12);         // and never by itself
    CHECK(thermostat.running_build() == kOld);
}

TEST_CASE("five crashes after the confirmation and nothing to return to: the version stays") {
    for (const Damage damage : {Damage::Erased, Damage::OneBit}) {
        CAPTURE(static_cast<int>(damage));
        Thermostat3 thermostat;
        prepare(thermostat);
        install_new(thermostat);
        thermostat.settle();
        CHECK(thermostat.running_state() == SlotState::Confirmed);
        damage_old(thermostat, damage);
        thermostat.crash_early(12);
        CHECK(thermostat.running_build() == kNew);
        CHECK(thermostat.running_state() == SlotState::Confirmed);
    }
}

TEST_CASE("many updates in turn") {
    Thermostat3 thermostat;
    prepare(thermostat);
    for (std::uint8_t build = 1; build <= 12; ++build) {
        CHECK(thermostat.install(version("2.0." + std::to_string(build), build, 3000)));
        thermostat.settle();
        CHECK(thermostat.running_build() == build);
        CHECK(thermostat.unit.running() == build % 2);
        check_steady(thermostat);
    }
}

TEST_CASE("a bit that changed in a slot or in the list of starts: the good version starts") {
    Thermostat3 thermostat;
    prepare(thermostat);
    install_new(thermostat);
    const std::size_t image = new_file().size();
    for (std::size_t i = 0; i < 400; ++i) {
        CAPTURE(i);
        const bool is_in_list = i < 256;  // both entries of the list, 32 bytes each, every other bit
        const std::size_t address = is_in_list ? Unit::kOtaData + (i % 2 * Flash::kSectorBytes) + (i / 8 % 32)
                                               : Unit::kSlots[1] + (i * 7919 % image);
        thermostat.rewind();
        install_new(thermostat);
        std::uint8_t byte = thermostat.unit.flash.read(address, 1).front();
        byte ^= static_cast<std::uint8_t>(1U << (i % 8));
        thermostat.unit.flash.place(address, {&byte, 1});
        thermostat.settle();
        CHECK((is_in_list || thermostat.running_build() == kOld));
    }
}

TEST_CASE("the same file installed twice, and it does not work any more: back once, and then it stays") {
    for (const bool is_old_bootloader : {false, true}) {
        for (const Conduct conduct : {Conduct::CrashLater, Conduct::NoStm32, Conduct::NoWifi, Conduct::NoWeb}) {
            CAPTURE(is_old_bootloader);
            CAPTURE(static_cast<int>(conduct));
            Thermostat3 thermostat;
            thermostat.unit.has_old_bootloader = is_old_bootloader;
            prepare(thermostat);
            thermostat.conducts[kOld] = conduct;
            const bool is_installed = thermostat.install(old_file());
            REQUIRE(is_installed);
            thermostat.settle();
            const int slot = thermostat.unit.running();
            CHECK(slot == 0);
            CHECK(thermostat.running_state() == SlotState::Confirmed);
            REQUIRE(thermostat.last.has_value());
            CHECK(thermostat.last->outcome == Outcome::Returned);
            const std::size_t changes = thermostat.unit.flash.changes();
            thermostat.settle();
            thermostat.settle();
            CHECK(thermostat.unit.running() == slot);
            CHECK(thermostat.unit.flash.changes() == changes);
            // A file that works is not in its way.
            thermostat.conducts.clear();
            install_new(thermostat);
            thermostat.settle();
            CHECK(thermostat.running_build() == kNew);
        }
    }
}

}  // namespace
}  // namespace ot3::test
