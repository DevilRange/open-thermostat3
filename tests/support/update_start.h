#pragma once

#include <doctest/doctest.h>

#include "healthy.h"
#include "memory_storage.h"
#include "ot3/update/version_guard.h"
#include "update_doubles.h"

namespace ot3::test {

using namespace ot3::update;

inline const FileFacts kOld = program("1.2.0", 2);
inline const FileFacts kNew = program("1.3.0", 3);

/// One start of a version. The other one is in the other slot.
struct Start {
    MemoryStorage storage;
    RecordStore store{storage};
    FakeSlots slots;
    VersionGuard guard{slots, store};
    Health health = kHealthy;
    std::uint32_t second = 0;

    void put_record(Outcome outcome, std::uint8_t starts = 0, ReturnReason reason = ReturnReason::None) {
        UpdateRecord record;
        record.from = kOld.version;
        record.to = kNew.version;
        record.build = kNew.build;
        record.outcome = outcome;
        record.starts = starts;
        record.reason = reason;
        REQUIRE(store.save(record));
    }
    Next run(const FileFacts& version, SlotState running, SlotState other, std::uint32_t crashes = 0) {
        slots.running = running;
        slots.other = other;
        slots.other_facts = version.build == kNew.build ? kOld : kNew;
        return guard.start(version, crashes, 0);
    }
    /// Until the trial has ended.
    Next finish_trial() {
        Next next = Next::GoOn;
        while (next == Next::GoOn && guard.is_on_trial()) {
            ++health.control_passes;
            next = guard.tick(second * 1000, health);
            ++second;
        }
        return next;
    }
    Outcome stored_outcome(ReturnReason reason) {
        UpdateRecord record;
        REQUIRE(store.load(record));
        CHECK(record.reason == reason);
        CHECK(guard.last()->outcome == record.outcome);
        return record.outcome;
    }
    bool has_stored() {
        UpdateRecord record;
        CHECK((guard.last() != nullptr) == store.load(record));
        return guard.last() != nullptr;
    }
};

}  // namespace ot3::test
