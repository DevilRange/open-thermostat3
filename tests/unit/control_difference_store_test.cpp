// F01: the learned difference in the flash storage.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "memory_storage.h"
#include "ot3/difference_store.h"
#include "ot3/fallback_limits.h"

namespace {

using namespace ot3::control;
using ot3::StoredType;
using ot3::sensors::usable_address;
using ot3::test::MemoryStorage;

constexpr const char* kKey = "roomSensDiff";
constexpr std::uint32_t kDayMs = 24 * fallback::kHourMs;
const RoomSensor kBle{.source = RoomSource::Ble, .ble_address = usable_address("a4:c1:38:01:02:03")};
const RoomSensor kOtherBle{.source = RoomSource::Ble, .ble_address = usable_address("a4:c1:38:01:02:04")};

/// Works for so long as the settings pass does. The number of failed writes.
int work(SensorDifference& difference, MemoryStorage& storage, std::uint32_t& now_ms, std::uint32_t duration_ms,
         float difference_k) {
    int failures = 0;
    for (std::uint32_t done_ms = 0; done_ms < duration_ms; done_ms += 10'000) {
        difference.observe(now_ms, difference_k);
        failures += store_difference(difference, storage, now_ms) ? 0 : 1;
        now_ms += 10'000;
    }
    return failures;
}

TEST_CASE("difference store: kept over a restart, for the same sensor only") {
    MemoryStorage storage;
    SensorDifference before;
    before.choose(kBle);
    std::uint32_t now_ms = 5000;
    CHECK(work(before, storage, now_ms, 5 * fallback::kHourMs, -1.2F) == 0);
    CHECK(storage.entries.empty());
    CHECK(work(before, storage, now_ms, 2 * fallback::kHourMs, -1.2F) == 0);
    CHECK(storage.written.size() == 1);

    SensorDifference after;
    restore_difference(after, storage);
    after.choose(kBle);
    CHECK(after.learned_k().value_or(0.0F) == doctest::Approx(-1.2));
    after.choose(kOtherBle);
    CHECK_FALSE(after.learned_k().has_value());

    SensorDifference of_another;
    restore_difference(of_another, storage);
    of_another.choose(kOtherBle);
    CHECK_FALSE(of_another.learned_k().has_value());
}

TEST_CASE("difference store: at most one write a day, also if writing fails") {
    MemoryStorage storage;
    storage.broken_keys = {kKey};
    SensorDifference difference;
    difference.choose(kBle);
    std::uint32_t now_ms = 5000;
    CHECK(work(difference, storage, now_ms, 7 * fallback::kHourMs, 1.0F) == 1);
    CHECK(work(difference, storage, now_ms, kDayMs, 2.0F) == 1);
    storage.broken_keys.clear();
    CHECK(work(difference, storage, now_ms, 3 * kDayMs, -2.0F) == 0);
    CHECK(storage.written.size() == 3);
}

TEST_CASE("difference store: after a refused write the same difference is stored a day later") {
    MemoryStorage storage;
    storage.broken_keys = {kKey};
    SensorDifference difference;
    difference.choose(kBle);
    std::uint32_t now_ms = 5000;
    CHECK(work(difference, storage, now_ms, 7 * fallback::kHourMs, -2.0F) == 1);
    CHECK(work(difference, storage, now_ms, 2 * kDayMs, -2.0F) == 2);  // still one a day
    storage.broken_keys.clear();
    CHECK(work(difference, storage, now_ms, kDayMs, -2.0F) == 0);
    CHECK(storage.written.size() == 1);
    CHECK(work(difference, storage, now_ms, 3 * kDayMs, -2.0F) == 0);
    CHECK(storage.written.size() == 1);  // it has not changed

    SensorDifference after;
    restore_difference(after, storage);
    after.choose(kBle);
    CHECK(after.learned_k().value_or(0.0F) == doctest::Approx(-2.0));
}

TEST_CASE("difference store: no entry or a damaged one is the same as nothing") {
    MemoryStorage good;
    SensorDifference difference;
    difference.choose(kBle);
    std::uint32_t now_ms = 5000;
    CHECK(work(difference, good, now_ms, 7 * fallback::kHourMs, 1.0F) == 0);
    const MemoryStorage::Entry entry = good.entries.at(kKey);
    CHECK(entry.type == StoredType::Blob);
    CHECK(entry.content.size() == 22);

    const auto is_restored = [](const MemoryStorage::Entry& stored) {
        MemoryStorage storage;
        storage.entries[kKey] = stored;
        SensorDifference restored;
        restore_difference(restored, storage);
        restored.choose(kBle);
        return restored.learned_k().has_value();
    };
    CHECK(is_restored(entry));
    MemoryStorage::Entry shorter = entry;
    shorter.content.pop_back();
    CHECK_FALSE(is_restored(shorter));
    MemoryStorage::Entry longer = entry;
    longer.content.push_back(std::byte{0});
    CHECK_FALSE(is_restored(longer));
    MemoryStorage::Entry of_other_type = entry;
    of_other_type.type = StoredType::Text;
    CHECK_FALSE(is_restored(of_other_type));
    MemoryStorage::Entry of_other_source = entry;
    of_other_source.content[0] = std::byte{9};
    CHECK_FALSE(is_restored(of_other_source));
    MemoryStorage::Entry not_a_number = entry;
    std::fill(not_a_number.content.begin() + 18, not_a_number.content.end(), std::byte{0xFF});
    CHECK_FALSE(is_restored(not_a_number));

    MemoryStorage empty;
    SensorDifference unknown;
    restore_difference(unknown, empty);
    unknown.choose(kBle);
    CHECK_FALSE(unknown.learned_k().has_value());
}

}  // namespace
