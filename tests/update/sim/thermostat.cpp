#include "sim/thermostat.h"

#include <doctest/doctest.h>

#include "healthy.h"
#include "ot3/update/installation.h"
#include "ot3/update_device/idf_slots.h"

namespace ot3::test {

using namespace update;

bool UnitStorage::write(std::string_view key, StoredType type, std::span<const std::byte> content) {
    return flash_.change_atomically([&] { CHECK(entries.write(key, type, content)); });
}

void UnitStorage::erase(std::string_view key) {
    if (entries.entries.contains(std::string(key))) {
        (void)flash_.change_atomically([&] { entries.erase(key); });
    }
}

Next Thermostat3::start_guard(VersionGuard& guard, const FileFacts& running, std::uint32_t early_crashes) {
    std::optional<Unit::Alone> alone;
    if (!can_misread_at_start) {
        alone.emplace(unit);
    }
    return guard.start(running, early_crashes, 0);
}

End Thermostat3::run_ours(bool is_crash, Conduct conduct) {
    IdfSlots slots;
    RecordStore store(storage);
    VersionGuard guard(slots, store);
    FileFacts facts;
    REQUIRE(slots.read_running(facts));
    EarlyCrashes crashes(kept_memory);
    if (start_guard(guard, facts, crashes.note_start(is_crash, facts.build)) == Next::Restart) {
        return End::Restart;
    }
    crashes.decide(guard.is_on_trial(), {});
    is_reduced = crashes.is_reduced();
    Health health = kHealthy;
    health.has_stm32_answered = conduct != Conduct::NoStm32;
    health.is_connected = conduct != Conduct::NoWifi;
    health.is_web_answering = conduct != Conduct::NoWeb;
    for (std::uint32_t second = 0; guard.is_on_trial(); ++second) {
        if (conduct == Conduct::CrashLater && second == 30) {
            return End::Crash;
        }
        if (conduct == Conduct::OwnerGoesBack && second == 30) {
            if (guard.end_trial() == Next::Restart) {
                return End::Restart;
            }
            break;
        }
        if (conduct == Conduct::OwnerRestarts && second == 30) {
            guard.prepare_restart(second * 1000, health);
            return End::Restart;
        }
        ++health.control_passes;
        if (guard.tick(second * 1000, health) == Next::Restart) {
            return End::Restart;
        }
    }
    last = guard.last() != nullptr ? std::optional(*guard.last()) : std::nullopt;
    return End::Steady;
}

End Thermostat3::start(bool is_crash) {
    ++starts;
    last.reset();
    const std::optional<int> slot = unit.start();
    REQUIRE(slot.has_value());  // the hardest rule: there is always a version that starts
    const auto known = conducts.find(running_build());
    const Conduct conduct = known == conducts.end() ? Conduct::Good : known->second;
    switch (conduct) {
        case Conduct::CrashAtOnce:
            return End::Crash;
        case Conduct::Vendors: {
            // Without a good entry in the list of starts it runs because it is in slot 0; then nothing is confirmed.
            const SlotState state = running_state();
            const bool is_confirmed = IdfSlots().confirm_running();
            CHECK((is_confirmed || state == SlotState::None || state == SlotState::Removed));
            return End::Steady;
        }
        default:
            return run_ours(is_crash, conduct);
    }
}

void Thermostat3::settle(bool is_crash) {
    for (int i = 0; i < 20; ++i) {
        try {
            const End end = start(is_crash);
            if (end == End::Steady) {
                return;
            }
            is_crash = end == End::Crash;
        } catch (const PowerCut&) {
            kept_memory.fill(kAfterPowerCut);
            is_crash = false;
        }
    }
    FAIL("no version runs steadily");
}

bool Thermostat3::install(const File& file) {
    FakePace pace;
    Progress progress;
    IdfSlots slots;
    RecordStore store(storage);
    VersionGuard guard(slots, store);
    FileFacts running;
    REQUIRE(slots.read_running(running));
    const Next next = start_guard(guard, running, 0);
    REQUIRE(next == Next::GoOn);
    const Thermostat unit_facts{.slot_bytes = Unit::kSlotBytes, .chip = {}, .efuse_block = {}};
    const FileReport report = check_file(file, unit_facts);
    REQUIRE(report.fault == FileFault::None);
    return store.works() && write_program(std::span(file).first(report.facts.size), slots, pace, progress) &&
           choose_other(report.facts, {}, slots, guard);
}

bool Thermostat3::go_back() {
    IdfSlots slots;
    RecordStore store(storage);
    VersionGuard guard(slots, store);
    FileFacts running;
    REQUIRE(slots.read_running(running));
    const Next next = start_guard(guard, running, 0);
    REQUIRE(next == Next::GoOn);
    return update::go_back({}, slots, guard);
}

void Thermostat3::crash_early(int times) {
    const std::uint8_t build = running_build();
    for (int i = 0; i < times && running_build() == build; ++i) {
        settle(true);
    }
}

std::uint8_t Thermostat3::running_build() {
    FileFacts facts;
    REQUIRE(IdfSlots().read_running(facts));
    return facts.build.front();
}

SlotState Thermostat3::running_state() {
    return IdfSlots().running_state();
}

void Thermostat3::remember() {
    unit.flash.remember();
    remembered_entries_ = storage.entries.entries;
    remembered_running_ = unit.running();
    remembered_memory_ = kept_memory;
}

void Thermostat3::rewind() {
    unit.flash.rewind();
    storage.entries.entries = remembered_entries_;
    unit.set_running(remembered_running_);
    kept_memory = remembered_memory_;
    starts = 0;
}

}  // namespace ot3::test
