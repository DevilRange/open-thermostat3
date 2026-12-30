// The stored record of the last change of version, its storage, and the counter of crashes (F08, sections 5 and 9).
#include "ot3/update/update_record.h"

#include <doctest/doctest.h>

#include <cstring>

#include "memory_storage.h"

namespace {

using namespace ot3::update;
using ot3::StoredType;
using ot3::test::MemoryStorage;

constexpr std::size_t kBytes = 1 + 32 + 32 + 32 + 6;

UpdateRecord example() {
    UpdateRecord record;
    (void)record.from.append("1.2.0");
    (void)record.to.append("1.3.0-with-a-name-of-32-letters!");
    record.build.fill(0xA5);
    record.before = {.stm32 = false, .partners = {.boiler = true, .room = true}};
    record.lost = {.boiler = false, .room = true};
    record.outcome = Outcome::Returned;
    record.reason = ReturnReason::Restarts;
    record.is_seen = true;
    record.starts = 3;
    return record;
}

bool is_same(const Partners& a, const Partners& b) {
    return a.boiler == b.boiler && a.room == b.room;
}

bool is_same(const UpdateRecord& a, const UpdateRecord& b) {
    return a.from.view() == b.from.view() && a.to.view() == b.to.view() && a.build == b.build &&
           a.before.stm32 == b.before.stm32 && a.outcome == b.outcome && a.reason == b.reason &&
           a.is_seen == b.is_seen && a.starts == b.starts && is_same(a.before.partners, b.before.partners) &&
           is_same(a.lost, b.lost);
}

std::vector<std::byte> stored_example() {
    MemoryStorage storage;
    RecordStore store(storage);
    REQUIRE(store.save(example()));
    std::vector<std::byte> bytes(200);
    bytes.resize(storage.read("last", StoredType::Blob, bytes).value());
    return bytes;
}

bool loads(const std::vector<std::byte>& bytes) {
    MemoryStorage storage;
    RecordStore store(storage);
    REQUIRE(storage.write("last", StoredType::Blob, bytes));
    UpdateRecord record = example();
    const bool is_loaded = store.load(record);
    CHECK(is_same(record, is_loaded ? record : UpdateRecord{}));
    return is_loaded;
}

TEST_CASE("record: comes back as it was stored") {
    MemoryStorage storage;
    RecordStore store(storage);
    UpdateRecord record = example();
    CHECK_FALSE(store.load(record));
    CHECK(is_same(record, UpdateRecord{}));
    for (const UpdateRecord& stored : {example(), UpdateRecord{}}) {
        REQUIRE(store.save(stored));
        REQUIRE(store.load(record));
        CHECK(is_same(record, stored));
    }
    store.erase();
    CHECK_FALSE(store.load(record));
}

TEST_CASE("record: layout 1 is fixed, a later version may only add to its end") {
    std::vector<std::byte> bytes = stored_example();
    CHECK(bytes.size() == kBytes);
    CHECK(std::memcmp(bytes.data(),
                      "\x01"
                      "1.2.0\0",
                      7) == 0);
    CHECK(bytes[97] == std::byte{0});           // no STM32
    CHECK(bytes[98] == std::byte{2});           // returned
    CHECK(bytes[99] == std::byte{6});           // restarts
    CHECK(bytes[102] == std::byte{1 + 2 + 8});  // boiler and room had answered, the room is lost
    CHECK(loads(bytes));
    bytes.resize(160, std::byte{0x77});
    CHECK(loads(bytes));
}

TEST_CASE("record: one without the partners tells that nobody is missing") {
    std::vector<std::byte> bytes = stored_example();
    bytes.pop_back();
    MemoryStorage storage;
    RecordStore store(storage);
    REQUIRE(storage.write("last", StoredType::Blob, bytes));
    UpdateRecord record;
    REQUIRE(store.load(record));
    CHECK(record.starts == 3);
    CHECK_FALSE(has_any(record.before.partners));
    CHECK_FALSE(has_any(record.lost));
}

TEST_CASE("record: what cannot be read counts as none") {
    const std::vector<std::byte> good = stored_example();
    const auto with = [&good](std::size_t at, int value) {
        std::vector<std::byte> bytes = good;
        bytes.at(at) = static_cast<std::byte>(value);
        return bytes;
    };
    CHECK_FALSE(loads(with(0, 2)));
    CHECK_FALSE(loads(with(1, 7)));
    CHECK_FALSE(loads(with(33, 0x7F)));
    CHECK(loads(with(98, 3)));
    CHECK_FALSE(loads(with(98, 4)));
    CHECK(loads(with(99, 7)));
    CHECK_FALSE(loads(with(99, 8)));
    CHECK_FALSE(loads({good.begin(), good.end() - 2}));
    CHECK(loads(with(97, 9)));
}

TEST_CASE("record: self-test of the storage") {
    MemoryStorage storage;
    RecordStore store(storage);
    CHECK(store.works());
    CHECK(store.works());
    CHECK(ot3::read_number<std::uint32_t>(storage, "test") == 2U);
}

}  // namespace
