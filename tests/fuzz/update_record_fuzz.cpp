// Any bytes as the stored record of the last update, with any state of the two slots: what a start makes of it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "accepted.h"
#include "fuzz_check.h"
#include "memory_storage.h"
#include "ot3/update/version_guard.h"
#include "update_doubles.h"

namespace {

using namespace ot3::update;
using ot3::test::Accepted;
using ot3::test::FakeSlots;
using ot3::test::MemoryStorage;
using ot3::test::program;
using ot3::test::require;

Accepted record_read("stored record read");
Accepted trial_ended("trial ended");

constexpr std::size_t kHead = 4;
constexpr unsigned kStates = 5;
constexpr std::uint32_t kLimitMs = 600'000;
constexpr Health kNothingWorks{
    .control_passes = 0,
    .is_storage_working = false,
    .has_stm32_answered = false,
    .has_network = false,
    .is_connected = false,
    .is_hotspot_up = false,
    .is_web_answering = false,
    .answering = {.boiler = false, .room = false},
    .missing = {.boiler = false, .room = false},
};

bool is_trial_start(SlotState state) {
    return state == SlotState::New || state == SlotState::OnTrial;
}

/// The stored record can be read again and tells of an end that the next start does not change.
void check_store(RecordStore& store) {
    UpdateRecord record;
    if (store.load(record)) {
        UpdateRecord again;
        require(store.save(record));
        require(store.load(again));
        require(again.to.view() == record.to.view() && again.build == record.build && again.starts == record.starts);
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size < kHead) {
        return 0;
    }
    const std::span input(data, size);
    FakeSlots slots;
    slots.running = static_cast<SlotState>(input[0] % kStates);
    slots.other = static_cast<SlotState>(input[1] % kStates);
    slots.has_other = input[2] % 2 != 0;
    slots.works = input[2] / 2 % 4 == 0 ? 0 : 100;
    const std::uint32_t crashes = input[3] % (EarlyCrashes::kTooMany + 2);

    MemoryStorage storage;
    RecordStore store(storage);
    const auto bytes = std::as_bytes(input.subspan(kHead));
    storage.put<std::uint8_t>("visit", input[2] / 8 % 4);
    storage.entries["last"] = {ot3::StoredType::Blob, {bytes.begin(), bytes.end()}};

    UpdateRecord stored;
    record_read.count_if(store.load(stored));
    VersionGuard guard(slots, store);
    const Next first = guard.start(program("1.3.0", input[3]), crashes, 0);
    if (!is_trial_start(slots.running) && crashes != EarlyCrashes::kTooMany) {
        // A version that has passed is never left because of what the record says. Only one that has lost its entry in
        // the list of starts can still have its trial before it.
        require(first == Next::GoOn && slots.done.empty());
        require(!guard.is_on_trial() || slots.running == SlotState::None);
    }
    if (first == Next::GoOn && guard.is_on_trial()) {
        // Without a single good sign the trial ends in time, and the version is left. Only if the other one was left
        // itself, this one stays: better than none, and than two that take turns.
        const bool can_return = slots.other != SlotState::Removed;
        const Next last = guard.tick(kLimitMs, kNothingWorks);
        require(!guard.is_on_trial());
        trial_ended.count_if(true);
        require((std::ranges::find(slots.done, "leave") != slots.done.end()) == can_return);
        require((last == Next::Restart) == (can_return && slots.works >= 0));
        require(last == Next::Restart || slots.done.back() == "confirm");
    }
    check_store(store);
    return 0;
}
