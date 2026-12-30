// Wrong reads of a program in the flash, as ESP-IDF up to 5.5.5 can make it while something else writes to the
// flash: it must not look like a damaged version (F08, section 4).
#include <doctest/doctest.h>

#include <functional>

#include "sim/thermostat.h"
#include "sim/versions.h"

namespace ot3::test {
namespace {

/// Tells the story until a version runs steadily, and checks which one. Returns how many reads there were.
std::size_t tell(Thermostat3& thermostat, const std::function<void(Thermostat3&)>& story, std::uint8_t expected) {
    thermostat.rewind();
    thermostat.unit.mapped_reads = 0;
    story(thermostat);
    thermostat.settle();
    const std::size_t reads = thermostat.unit.mapped_reads;
    thermostat.unit.misread.reset();  // the questions of this test read too
    CHECK(thermostat.running_build() == expected);
    if (thermostat.can_misread_at_start) {
        thermostat.settle();  // what the wrong read has left open, the next start puts right
        CHECK(thermostat.running_build() == expected);
    }
    CHECK(thermostat.running_state() == update::SlotState::Confirmed);
    return reads;
}

/// Tells the story once for each read that the running version makes, with wrong ones from there on. The end is always
/// the same.
void misread_everywhere(Thermostat3& thermostat, const std::function<void(Thermostat3&)>& story,
                        std::uint8_t expected) {
    thermostat.remember();
    const std::size_t reads = tell(thermostat, story, expected);
    CHECK(reads > 0);
    for (const std::size_t most_misreads : {1U, 3U}) {
        for (const bool is_front : {false, true}) {
            CAPTURE(most_misreads);
            CAPTURE(is_front);
            thermostat.unit.most_misreads = most_misreads;
            thermostat.unit.is_front_misread = is_front;
            for (std::size_t read = 0; read < reads; ++read) {
                CAPTURE(read);
                thermostat.unit.misread = read;
                (void)tell(thermostat, story, expected);
            }
        }
    }
}

void install_new(Thermostat3& thermostat) {
    const bool is_installed = thermostat.install(new_file());
    CHECK(is_installed);
}

void check_stories(bool is_old_bootloader, bool can_misread_at_start) {
    CAPTURE(is_old_bootloader);
    CAPTURE(can_misread_at_start);
    Thermostat3 thermostat;
    thermostat.unit.has_old_bootloader = is_old_bootloader;
    thermostat.can_misread_at_start = can_misread_at_start;
    prepare(thermostat);
    misread_everywhere(thermostat, install_new, kNew);
    thermostat.rewind();
    thermostat.conducts[kNew] = Conduct::NoWifi;
    misread_everywhere(thermostat, install_new, kOld);
    CHECK(thermostat.last->outcome == update::Outcome::Returned);

    thermostat.rewind();
    thermostat.conducts.clear();
    install_new(thermostat);
    thermostat.settle();
    misread_everywhere(
        thermostat,
        [](Thermostat3& unit) {
            const bool is_chosen = unit.go_back();
            CHECK(is_chosen);
        },
        kOld);
}

TEST_CASE("wrong reads: a good version is installed, a bad one is left, and going back works") {
    check_stories(false, false);
    check_stories(true, false);
}

TEST_CASE("wrong reads even at the start: the same version runs, at the latest after the next start") {
    check_stories(false, true);
    check_stories(true, true);
}

TEST_CASE("wrong reads for up to 1.2 s: a refused update leaves the running version as the next one") {
    for (const bool is_old_bootloader : {false, true}) {
        Thermostat3 thermostat;
        thermostat.unit.has_old_bootloader = is_old_bootloader;
        prepare(thermostat);
        install_new(thermostat);
        const std::size_t reads = thermostat.unit.mapped_reads;
        thermostat.unit.most_misreads = 1'000'000;
        int refused = 0;
        for (std::size_t read = 0; read < reads; ++read) {
            for (int pauses = 0; pauses < 7; ++pauses) {  // of 200 ms; ESP-IDF erases a sector in 400 ms at most
                CAPTURE(read);
                CAPTURE(pauses);
                thermostat.rewind();
                thermostat.unit.mapped_reads = 0;
                thermostat.unit.misread = read;
                thermostat.unit.pauses_with_misreads = pauses;
                const bool is_installed = thermostat.install(new_file());
                thermostat.unit.misread.reset();
                thermostat.unit.pauses_with_misreads = 0;
                thermostat.settle();
                CHECK(thermostat.running_build() == (is_installed ? kNew : kOld));
                CHECK(thermostat.running_state() == update::SlotState::Confirmed);
                refused += is_installed ? 0 : 1;
            }
        }
        CHECK(refused > 0);
    }
}

}  // namespace
}  // namespace ot3::test
