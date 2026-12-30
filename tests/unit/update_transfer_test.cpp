// Taking a file from the browser, the progress shown meanwhile, the lock, and writing the slot (F08, sections 4 and 9).
#include <doctest/doctest.h>

#include "memory_storage.h"
#include "ot3/update/installation.h"
#include "ot3/update/update_lock.h"
#include "update_doubles.h"

namespace {

using namespace ot3::update;
using namespace ot3::test;

constexpr Thermostat kUnit = {
    .slot_bytes = 100'000, .chip = {.value = 2}, .efuse_block = {.value = 103}, .number = {2, 0, 0, 0, 0, 1}};

struct Transfer {
    FakePace pace;
    Progress progress;
    Reception reception{pace, progress};
    File memory = File(kUnit.slot_bytes);

    Reception::Result take(FakeBrowser& browser, std::size_t file_bytes) {
        progress.begin();
        return reception.run(browser, memory, file_bytes, kUnit);
    }
    Reception::Result take(const File& file) {
        FakeBrowser browser(pace, file);
        return take(browser, file.size());
    }
    std::string shown() const {
        Progress::Text text;
        progress.put_text(text);
        return std::string(text.view());
    }
};

TEST_CASE("transfer: a good file, in pieces of any size") {
    const File file = make_image({});
    for (const std::size_t piece : {std::size_t{1}, std::size_t{1460}, std::size_t{1'000'000}}) {
        Transfer transfer;
        FakeBrowser browser(transfer.pace, file);
        browser.piece = piece;
        CHECK(transfer.take(browser, file.size()) == Reception::Result::Good);
        CHECK(transfer.reception.report().facts.size == file.size());
        CHECK(std::equal(file.begin(), file.end(), transfer.memory.begin()));
        CHECK(transfer.shown() == "run:50:1.3.0");
        CHECK(transfer.pace.pauses > 1);
    }
}

TEST_CASE("transfer: a wrong file is refused after its first 33 KB, a too long one before its first byte") {
    Transfer transfer;
    File file = make_image({.project = "smart-lamp"});
    FakeBrowser wrong(transfer.pace, file);
    CHECK(transfer.take(wrong, file.size()) == Reception::Result::BadFile);
    CHECK(transfer.reception.report().fault == FileFault::Project);
    CHECK(wrong.sent == kHeadBytes);

    FakeBrowser endless(transfer.pace, file);
    CHECK(transfer.take(endless, kUnit.slot_bytes + 1) == Reception::Result::BadFile);
    CHECK(transfer.reception.report().fault == FileFault::Size);
    CHECK(endless.sent == 0);

    file = make_image({});
    file.at(30'000) ^= 1;
    CHECK(transfer.take(file) == Reception::Result::BadFile);
    CHECK(transfer.reception.report().fault == FileFault::Damaged);
    CHECK(transfer.take(File{}) == Reception::Result::BadFile);
    CHECK(transfer.reception.report().fault == FileFault::NotFirmware);
}

TEST_CASE("transfer: silence, endless upload, lost connection") {
    const File file = make_image({});
    for (const std::size_t stop : {std::size_t{0}, std::size_t{100}, kHeadBytes, file.size() - 1}) {
        Transfer transfer;
        FakeBrowser silent(transfer.pace, file);
        silent.silent_from = stop;
        const std::uint32_t begin = transfer.pace.now;
        CHECK(transfer.take(silent, file.size()) == Reception::Result::Timeout);
        CHECK(transfer.pace.now - begin < 15'100);
        CHECK(transfer.pace.now - begin >= 15'000);
        FakeBrowser closed(transfer.pace, file);
        closed.closed_at = stop;
        CHECK(transfer.take(closed, file.size()) == Reception::Result::Lost);
    }
    Transfer transfer;
    FakeBrowser slow(transfer.pace, file);
    slow.piece = 1;
    slow.ms_per_piece = 4000;
    const std::uint32_t begin = transfer.pace.now;
    CHECK(transfer.take(slow, file.size()) == Reception::Result::Timeout);
    CHECK(transfer.pace.now - begin == 300'000);
    CHECK(slow.sent == 75);
    CHECK(transfer.pace.longest_without_pause_ms <= 2000);
}

TEST_CASE("transfer: gaps of up to 14 s do no harm, and the other tasks run meanwhile") {
    const File file = make_image({});
    for (const std::uint32_t gap_ms : {3000U, 7000U, 14'000U}) {
        Transfer transfer;
        FakeBrowser browser(transfer.pace, file);
        browser.piece = file.size() / 3;
        browser.ms_per_piece = gap_ms;
        const std::uint32_t begin = transfer.pace.now;
        CHECK(transfer.take(browser, file.size()) == Reception::Result::Good);
        CHECK(transfer.pace.now - begin >= 3 * gap_ms);
        CHECK(transfer.pace.longest_without_pause_ms <= 2000);
    }
}

TEST_CASE("reception: a slow connection never looks like a task that is stuck") {
    const File file = make_image({});
    for (const std::size_t bytes_per_piece : {100U, 250U, 500U, 600U, 2500U}) {
        Transfer transfer;
        FakeBrowser slow(transfer.pace, file);
        slow.piece = bytes_per_piece;
        slow.ms_per_piece = 500;
        const Reception::Result result = transfer.take(slow, file.size());
        CHECK((result == Reception::Result::Good || result == Reception::Result::Timeout));
        CHECK(transfer.pace.longest_without_pause_ms <= 2000);
    }
}

TEST_CASE("progress: the texts of the original, and a fourth part for a failure") {
    Transfer transfer;
    Progress& progress = transfer.progress;
    CHECK(transfer.shown() == "idle:");
    progress.begin();
    CHECK(transfer.shown() == "run:0:");
    progress.name("1:3");
    progress.note_transferred(10, 100);
    CHECK(transfer.shown() == "run:5:1-3");
    progress.note_written(0, 100);
    CHECK(transfer.shown() == "run:50:1-3");
    progress.note_written(200, 100);
    CHECK(transfer.shown() == "run:99:1-3");
    progress.note_written(0, 0);
    CHECK(transfer.shown() == "run:99:1-3");
    progress.finish();
    CHECK(transfer.shown() == "done:100:1-3");
    progress.name("1.3.0-with-a-name-of-32-letters!");
    progress.fail("timeout", 1000);
    CHECK(transfer.shown() == "fail:0:1.3.0-with-a-name-of-32-letters!:timeout");
    progress.tick(600'999);
    CHECK(transfer.shown().starts_with("fail"));
    progress.tick(601'000);
    CHECK(transfer.shown() == "idle:");
}

TEST_CASE("progress: a failure told while the reader has already taken its time stays for its full time") {
    Transfer transfer;
    Progress& progress = transfer.progress;
    constexpr std::uint32_t kLate = 0xffff'fff0;  // the counter wraps while the failure is shown
    for (const std::uint32_t failed_ms : {1000U, kLate}) {
        progress.begin();
        progress.fail("lost", failed_ms);
        progress.tick(failed_ms - 1);
        CHECK(transfer.shown() == "fail:0::lost");
        progress.tick(failed_ms - 30'000);
        CHECK(transfer.shown() == "fail:0::lost");
        progress.tick(failed_ms + 599'999);
        CHECK(transfer.shown() == "fail:0::lost");
        progress.tick(failed_ms + 600'000);
        CHECK(transfer.shown() == "idle:");
    }
}

TEST_CASE("lock: one at a time, and only its holder gives it back") {
    UpdateLock lock;
    CHECK(lock.holder() == LockHolder::Nobody);
    CHECK(lock.try_take(LockHolder::File));
    CHECK_FALSE(lock.try_take(LockHolder::Stm32));
    CHECK_FALSE(lock.try_take(LockHolder::File));
    lock.release(LockHolder::Stm32);
    CHECK(lock.holder() == LockHolder::File);
    lock.release(LockHolder::File);
    CHECK(lock.try_take(LockHolder::GoingBack));
}

struct Writing {
    MemoryStorage storage;
    RecordStore store{storage};
    FakeSlots slots;
    VersionGuard guard{slots, store};
    FakePace pace;
    Progress progress;
    File file = make_image({});

    Writing() { CHECK(guard.start(program("1.2.0", 2), 0, 0) == Next::GoOn); }

    bool run(bool has_stm32 = true) {
        FileFacts facts = program("1.3.0", 3);
        facts.size = file.size();
        File longer = file;
        longer.resize(file.size() + 5000);
        return write_program(std::span(longer).first(facts.size), slots, pace, progress) &&
               choose_other(facts, {.stm32 = has_stm32}, slots, guard);
    }
};

TEST_CASE("installation: the firmware alone, in parts of 4 KB, then the record, then the choice") {
    Writing writing;
    REQUIRE(writing.run(false));
    CHECK(writing.slots.written == writing.file);
    CHECK(writing.slots.done.size() == 3 + ((writing.file.size() + 4095) / 4096));
    CHECK(writing.slots.done.front() == "begin");
    CHECK(writing.slots.done.back() == "start other");
    UpdateRecord record;
    REQUIRE(writing.store.load(record));
    CHECK(record.from.view() == "1.2.0");
    CHECK(record.to.view() == "1.3.0");
    CHECK(record.build == program("", 3).build);
    CHECK_FALSE(record.before.stm32);
    CHECK(record.outcome == Outcome::Pending);
}

TEST_CASE("installation: the flash fails at each step") {
    Writing good;
    REQUIRE(good.run());
    for (int works = 0; works < static_cast<int>(good.slots.done.size()); ++works) {
        Writing writing;
        writing.slots.works = works;
        CHECK_FALSE(writing.run());
        CHECK(writing.slots.done.size() == static_cast<std::size_t>(works) + 1);
        CHECK(writing.guard.last() == nullptr);
        UpdateRecord record;
        CHECK_FALSE(writing.store.load(record));
    }
}

TEST_CASE("installation: without a record nothing is switched") {
    Writing writing;
    writing.storage.broken_keys.insert("last");
    CHECK_FALSE(writing.run());
    CHECK(writing.slots.done.back() == "finish");
    CHECK(writing.guard.last() == nullptr);
}

TEST_CASE("going back: also if that cannot be stored") {
    Writing writing;
    writing.slots.other_facts = program("1.1.0", 1);
    writing.slots.other = SlotState::Confirmed;
    writing.storage.broken_keys = {"last", "visit"};
    CHECK(go_back({}, writing.slots, writing.guard));
    CHECK(writing.guard.last() == nullptr);
}

TEST_CASE("going back: with an old bootloader only the record knows that the other version has failed") {
    Writing writing;
    writing.slots.other_facts = program("1.3.0", 3);
    writing.slots.other = SlotState::Confirmed;
    CHECK(writing.guard.announce(writing.slots.other_facts, {}));
    UpdateRecord record = *writing.guard.last();
    record.outcome = Outcome::Returned;
    record.reason = ReturnReason::Wifi;
    CHECK(writing.store.save(record));
    writing.slots.running = SlotState::Confirmed;
    writing.slots.other = SlotState::New;
    VersionGuard again(writing.slots, writing.store);
    CHECK(again.start(program("1.2.0", 2), 0, 0) == Next::GoOn);
    CHECK_FALSE(go_back({}, writing.slots, again));
}

TEST_CASE("going back: only to a version that has not failed") {
    Writing writing;
    writing.slots.other_facts = program("1.1.0", 1);
    writing.slots.other = SlotState::Removed;
    CHECK_FALSE(go_back({}, writing.slots, writing.guard));
    writing.slots.other = SlotState::Confirmed;
    writing.slots.has_other = false;
    CHECK_FALSE(go_back({}, writing.slots, writing.guard));
    CHECK(writing.slots.done.empty());
    writing.slots.has_other = true;
    CHECK(go_back({}, writing.slots, writing.guard));
    CHECK(writing.guard.last()->to.view() == "1.1.0");
    writing.slots.works = 0;
    CHECK_FALSE(go_back({}, writing.slots, writing.guard));
    CHECK(writing.guard.last() == nullptr);
}

}  // namespace
