#pragma once

#include "memory_storage.h"
#include "ot3/plan_storage.h"

namespace ot3::test {

/// All places of holds and schedule: this is the one of the hold, the others stand beside it.
struct PlanInMemory final : EntriesInMemory {
    operator schedule::PlanStorage() { return {*this, {settings, ours}}; }

    MemoryStorage ours;
    MemoryStorage settings;
};

}  // namespace ot3::test
