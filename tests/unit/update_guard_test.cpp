// What a start makes of the stored record and of ESP-IDF's list of starts, and how a trial ends (F08, section 5).
// tests/update/ does the same on ESP-IDF's own code, with the power cut at every change of the flash.
#include <doctest/doctest.h>

#include "ot3/update/installation.h"
#include "update_start.h"

namespace {

using namespace ot3::update;
using namespace ot3::test;
using Calls = std::vector<std::string>;

TEST_CASE("start: without an update nothing is written") {
    Start start;
    CHECK(start.run(kOld, SlotState::Confirmed, SlotState::None) == Next::GoOn);
    CHECK_FALSE(start.guard.is_on_trial());
    CHECK(start.guard.seconds_left(0) == 0);
    CHECK(start.guard.returns_by_itself());
    CHECK(start.guard.tick(0, start.health) == Next::GoOn);
    start.guard.prepare_restart(0, start.health);
    start.guard.close_notice();
    CHECK(start.slots.done.empty());
    CHECK(start.storage.written.empty());
}

TEST_CASE("start: a good new version passes its trial, record first") {
    Start start;
    start.put_record(Outcome::Pending);
    CHECK(start.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    CHECK(start.guard.is_on_trial());
    CHECK(start.guard.seconds_left(0) == 600);
    CHECK(start.guard.last()->starts == 1);
    CHECK(start.finish_trial() == Next::GoOn);
    CHECK(start.second == 61);
    CHECK(start.stored_outcome(ReturnReason::None) == Outcome::Confirmed);
    CHECK(start.slots.done == Calls{"confirm"});
    CHECK(start.store.bootloader() == Bootloader::KnowsTrials);
    CHECK(start.storage.written.size() == 4);  // the example, the bootloader, the start, the confirmation
}

TEST_CASE("start: a version that fails its trial is left, with the reason") {
    Start start;
    start.put_record(Outcome::Pending);
    CHECK(start.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    start.health.has_stm32_answered = false;
    CHECK(start.finish_trial() == Next::Restart);
    CHECK(start.stored_outcome(ReturnReason::Stm32) == Outcome::Returned);
    CHECK(start.slots.done == Calls{"leave"});
    CHECK_FALSE(start.guard.is_on_trial());
}

TEST_CASE("start: the old version finds out what became of the new one") {
    struct Row {
        Outcome outcome;
        std::uint8_t starts;
        SlotState other;
        bool is_returned;
        bool is_kept;
    };
    for (const Row& row : {
             Row{Outcome::Pending, 0, SlotState::None, false, false},       // the power went before the choice
             Row{Outcome::Pending, 0, SlotState::Removed, true, true},      // crashed before it could count its start
             Row{Outcome::Pending, 1, SlotState::Removed, true, true},      // crashed later
             Row{Outcome::Pending, 1, SlotState::None, true, true},         // and the list lost its entry
             Row{Outcome::Confirmed, 1, SlotState::Removed, true, true},    // the power went during the confirmation
             Row{Outcome::Confirmed, 1, SlotState::None, true, true},       // the same, a moment later
             Row{Outcome::Confirmed, 1, SlotState::Confirmed, false, true}  // another tool has switched
         }) {
        Start start;
        start.put_record(row.outcome, row.starts);
        CHECK(start.run(kOld, SlotState::Confirmed, row.other) == Next::GoOn);
        CHECK(start.has_stored() == row.is_kept);
        if (row.is_kept) {
            CHECK(start.stored_outcome(row.is_returned ? ReturnReason::Crash : ReturnReason::None) ==
                  (row.is_returned ? Outcome::Returned : Outcome::Confirmed));
        }
        CHECK(start.slots.done.empty());
    }
}

TEST_CASE("start: a confirmed version whose place in the other slot was given to another file") {
    Start start;
    start.put_record(Outcome::Confirmed, 1);
    start.slots.has_other = false;
    CHECK(start.run(kOld, SlotState::Confirmed, SlotState::None) == Next::GoOn);
    CHECK(start.stored_outcome(ReturnReason::None) == Outcome::Confirmed);
    start.slots.has_other = true;
    start.slots.running = SlotState::Confirmed;
    start.slots.other_facts = program("1.4.0", 4);
    CHECK(start.guard.start(kOld, 0, 0) == Next::GoOn);
    CHECK(start.stored_outcome(ReturnReason::None) == Outcome::Confirmed);
}

TEST_CASE("start: the reason that the new version has stored is kept, and the notice can be closed") {
    Start start;
    start.put_record(Outcome::Returned, 1, ReturnReason::Wifi);
    CHECK(start.run(kOld, SlotState::Confirmed, SlotState::Removed) == Next::GoOn);
    CHECK(start.stored_outcome(ReturnReason::Wifi) == Outcome::Returned);
    CHECK_FALSE(start.guard.last()->is_seen);
    start.guard.close_notice();
    start.guard.close_notice();
    CHECK(start.guard.last()->is_seen);
    CHECK(start.storage.written.size() == 2);
}

TEST_CASE("start: the new version runs confirmed, whatever the record says") {
    Start start;
    start.put_record(Outcome::Pending, 1);
    CHECK(start.run(kNew, SlotState::Confirmed, SlotState::Confirmed) == Next::GoOn);
    CHECK(start.stored_outcome(ReturnReason::None) == Outcome::Confirmed);

    Start cut_before_return;
    cut_before_return.put_record(Outcome::Returned, 1, ReturnReason::Restarts);
    CHECK(cut_before_return.run(kNew, SlotState::Confirmed, SlotState::Confirmed) == Next::GoOn);
    CHECK_FALSE(cut_before_return.has_stored());
}

TEST_CASE("start: five crashes in a row, once") {
    for (const std::uint32_t crashes : {0U, 4U, 5U, 6U}) {
        Start start;
        start.put_record(Outcome::Confirmed, 1);
        const Next next = start.run(kNew, SlotState::Confirmed, SlotState::Confirmed, crashes);
        CHECK((next == Next::Restart) == (crashes == 5));
        CHECK(start.slots.done == (crashes == 5 ? Calls{"leave"} : Calls{}));
        if (crashes == 5) {
            CHECK(start.stored_outcome(ReturnReason::Restarts) == Outcome::Returned);
        }
    }
}

TEST_CASE("start: five crashes, and the program in the other slot has never been chosen: it gets a trial") {
    Start start;
    start.store.note_bootloader(Bootloader::KnowsTrials);
    CHECK(start.run(kOld, SlotState::Confirmed, SlotState::None, 5) == Next::Restart);
    CHECK(start.slots.done == Calls{"start other"});
    CHECK(start.stored_outcome(ReturnReason::None) == Outcome::Pending);
    CHECK(start.guard.last()->to.view() == "1.3.0");
    VersionGuard next(start.slots, start.store);
    start.slots.running = SlotState::OnTrial;
    start.slots.other = SlotState::Confirmed;
    CHECK(next.start(kNew, 0, 0) == Next::GoOn);
    CHECK(next.is_on_trial());

    Start damaged;  // it cannot be started, so this one goes on, and tells it
    damaged.slots.works = 0;
    CHECK(damaged.run(kOld, SlotState::Confirmed, SlotState::None, 5) == Next::GoOn);
    CHECK(damaged.stored_outcome(ReturnReason::Restarts) == Outcome::Kept);
}

TEST_CASE("start: five crashes beside an untried program, and the bootloader may not bring this version back") {
    for (const Bootloader bootloader : {Bootloader::Unknown, Bootloader::Old}) {
        for (const bool is_vendors : {false, true}) {
            Start start;
            start.store.note_bootloader(bootloader);
            start.slots.running = SlotState::Confirmed;
            start.slots.other = SlotState::None;
            start.slots.other_facts = kNew;
            start.slots.other_facts.is_vendors = is_vendors;
            CHECK(start.guard.start(kOld, 5, 0) == (is_vendors ? Next::Restart : Next::GoOn));
            CHECK(start.slots.done == (is_vendors ? Calls{"start other"} : Calls{"confirm"}));
            CHECK(start.guard.last()->outcome == (is_vendors ? Outcome::Pending : Outcome::Kept));
            CHECK(start.guard.last()->reason == (is_vendors ? ReturnReason::None : ReturnReason::Restarts));
        }
    }
}

TEST_CASE("start: five crashes of a version that has no record, and with nothing to return to") {
    Start start;
    CHECK(start.run(kNew, SlotState::Confirmed, SlotState::Confirmed, 5) == Next::Restart);
    CHECK(start.guard.last()->from.view() == "1.2.0");
    CHECK(start.guard.last()->to.view() == "1.3.0");

    Start alone;
    alone.store.note_bootloader(Bootloader::KnowsTrials);
    alone.slots.works = 0;
    CHECK(alone.run(kNew, SlotState::Confirmed, SlotState::None, 5) == Next::GoOn);
    CHECK(alone.stored_outcome(ReturnReason::Restarts) == Outcome::Kept);
    CHECK_FALSE(alone.guard.last()->is_seen);
    CHECK(alone.slots.done == Calls{"start other", "leave", "confirm"});
}

TEST_CASE("start: never back to a version that was left itself") {
    Start marked;  // in the list of starts
    CHECK(marked.run(kOld, SlotState::Confirmed, SlotState::Removed, 5) == Next::GoOn);
    CHECK(marked.slots.done.empty());

    Start noted;  // an old bootloader leaves no mark there, but the record tells it
    noted.put_record(Outcome::Returned, 3, ReturnReason::Restarts);
    CHECK(noted.run(kOld, SlotState::Confirmed, SlotState::New, 5) == Next::GoOn);
    CHECK(noted.slots.done.empty());

    Start other;  // by now a different version is in the other slot
    other.put_record(Outcome::Returned, 3, ReturnReason::Restarts);
    other.slots.other_facts = program("1.4.0", 4);
    other.slots.running = SlotState::Confirmed;
    other.slots.other = SlotState::Confirmed;
    CHECK(other.guard.start(kOld, 5, 0) == Next::Restart);

    Start last;  // on trial, and the only one that is left: it stays, whatever its faults
    last.put_record(Outcome::Pending);
    CHECK(last.run(kNew, SlotState::OnTrial, SlotState::Removed) == Next::GoOn);
    last.health.has_stm32_answered = false;
    CHECK(last.finish_trial() == Next::GoOn);
    CHECK(last.slots.done == Calls{"confirm"});
    CHECK(last.stored_outcome(ReturnReason::Stm32) == Outcome::Kept);
    CHECK_FALSE(last.guard.last()->is_seen);
}

TEST_CASE("start: a version that was kept, although it did not pass") {
    for (const SlotState state : {SlotState::New, SlotState::OnTrial}) {
        Start cut;  // the power went before the confirmation
        cut.put_record(Outcome::Kept, 1, ReturnReason::Wifi);
        CHECK(cut.run(kNew, state, SlotState::None) == Next::GoOn);
        CHECK_FALSE(cut.guard.is_on_trial());
        CHECK(cut.slots.done == Calls{"confirm"});
        CHECK(cut.stored_outcome(ReturnReason::Wifi) == Outcome::Kept);
    }
    for (const Outcome before : {Outcome::Pending, Outcome::Returned}) {
        Start removed;  // the trial was cut off, and the bootloader found nothing else that starts
        removed.put_record(before, 1);
        CHECK(removed.run(kNew, SlotState::Removed, SlotState::Confirmed) == Next::GoOn);
        CHECK(removed.stored_outcome(ReturnReason::Crash) == Outcome::Kept);
    }
    Start known;
    known.put_record(Outcome::Returned, 1, ReturnReason::Web);
    CHECK(known.run(kNew, SlotState::Removed, SlotState::Confirmed) == Next::GoOn);
    CHECK(known.stored_outcome(ReturnReason::Web) == Outcome::Kept);

    Start lost;  // the same, only that its entry in the list is lost too
    lost.put_record(Outcome::Pending, 1);
    CHECK(lost.run(kNew, SlotState::None, SlotState::Confirmed) == Next::GoOn);
    CHECK_FALSE(lost.guard.is_on_trial());
    CHECK(lost.stored_outcome(ReturnReason::Crash) == Outcome::Kept);

    Start steady;  // and at every further start nothing is written
    steady.put_record(Outcome::Kept, 1, ReturnReason::Web);
    const std::size_t written = steady.storage.written.size();
    CHECK(steady.run(kNew, SlotState::Confirmed, SlotState::None) == Next::GoOn);
    CHECK(steady.storage.written.size() == written);
    CHECK(steady.slots.done.empty());
}

TEST_CASE("start: on trial without a good sign, beside a version that was left itself (found by the fuzz target)") {
    // Its input was 0b 09 0d 0b: started as "new", the other one removed, four early crashes, no record.
    Start start;
    start.health = {};
    CHECK(start.run(kNew, SlotState::New, SlotState::Removed, 4) == Next::GoOn);
    REQUIRE(start.guard.is_on_trial());
    CHECK(start.guard.tick(600'000, start.health) == Next::GoOn);
    CHECK_FALSE(start.guard.is_on_trial());
    CHECK(start.slots.done == Calls{"confirm"});  // it stays, and its next start is no trial any more

    Start other;  // the same beside a version that may run: that one starts
    other.health = {};
    CHECK(other.run(kNew, SlotState::New, SlotState::Confirmed, 4) == Next::GoOn);
    CHECK(other.guard.tick(600'000, other.health) == Next::Restart);
    CHECK(other.slots.done == Calls{"leave"});
}

TEST_CASE("start: a trial that the bootloader knows nothing of is made up for, once") {
    Start good;
    good.put_record(Outcome::Pending);
    CHECK(good.run(kNew, SlotState::None, SlotState::Confirmed) == Next::GoOn);
    CHECK(good.guard.is_on_trial());
    CHECK(good.finish_trial() == Next::GoOn);
    CHECK(good.stored_outcome(ReturnReason::None) == Outcome::Confirmed);
    CHECK(good.guard.returns_by_itself());

    Start bad;  // and it leads back, if the other version is good after all
    bad.put_record(Outcome::Pending);
    bad.store.note_bootloader(Bootloader::Old);
    CHECK(bad.run(kNew, SlotState::None, SlotState::Confirmed) == Next::GoOn);
    CHECK_FALSE(bad.guard.returns_by_itself());  // what is known of the bootloader stays known
    bad.health.is_connected = false;
    CHECK(bad.finish_trial() == Next::Restart);
    CHECK(bad.stored_outcome(ReturnReason::Wifi) == Outcome::Returned);
}

TEST_CASE("start: installed by USB, the trial needs the STM32") {
    Start start;
    CHECK(start.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    CHECK(start.guard.is_on_trial());
    CHECK(start.guard.last()->from.view() == "1.2.0");
    start.health.has_stm32_answered = false;
    CHECK(start.finish_trial() == Next::Restart);
}

TEST_CASE("start: a bootloader without trial starts") {
    for (std::uint8_t starts = 0; starts <= 3; ++starts) {
        Start start;
        start.put_record(Outcome::Pending, starts);
        const Next next = start.run(kNew, SlotState::New, SlotState::Confirmed);
        CHECK((next == Next::Restart) == (starts == 3));
        CHECK_FALSE(start.guard.returns_by_itself());
        CHECK(start.stored_outcome(starts == 3 ? ReturnReason::Crash : ReturnReason::None) ==
              (starts == 3 ? Outcome::Returned : Outcome::Pending));
        CHECK(start.guard.last()->starts == std::min(starts + 1, 3));
    }
    for (const std::uint32_t crashes : {4U, 5U, 6U}) {  // and the storage does not work, so no start is counted
        Start start;
        const Next next = start.run(kNew, SlotState::New, SlotState::Confirmed, crashes);
        CHECK((next == Next::Restart) == (crashes >= 5));
    }
    Start later;  // the page has to warn before the next update too
    later.store.note_bootloader(Bootloader::Old);
    CHECK(later.run(kNew, SlotState::Confirmed, SlotState::Confirmed) == Next::GoOn);
    CHECK_FALSE(later.guard.returns_by_itself());
    CHECK(later.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);  // replaced by USB
    CHECK(later.guard.returns_by_itself());
    CHECK(later.store.bootloader() == Bootloader::KnowsTrials);
    Start back;  // the old version was chosen again and must not be on trial
    back.put_record(Outcome::Returned, 3, ReturnReason::Crash);
    CHECK(back.run(kOld, SlotState::New, SlotState::New) == Next::GoOn);
    CHECK_FALSE(back.guard.is_on_trial());
    CHECK(back.slots.done == Calls{"confirm"});
    Start confirmed;  // the power went between the record and the confirmation
    confirmed.put_record(Outcome::Confirmed, 1);
    CHECK(confirmed.run(kNew, SlotState::New, SlotState::Confirmed) == Next::GoOn);
    CHECK_FALSE(confirmed.guard.is_on_trial());
    CHECK(confirmed.slots.done == Calls{"confirm"});
    Start third;  // a version from elsewhere, while the record is about another return
    third.put_record(Outcome::Returned, 3, ReturnReason::Crash);
    CHECK(third.run(program("1.4.0", 4), SlotState::New, SlotState::New) == Next::GoOn);
    CHECK(third.guard.is_on_trial());
}

TEST_CASE("trial: a restart that the owner wants") {
    Start passed;
    passed.put_record(Outcome::Pending);
    CHECK(passed.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    passed.health.control_passes = 1;
    CHECK(passed.guard.tick(0, passed.health) == Next::GoOn);
    for (int second = 1; second <= 59; ++second) {
        ++passed.health.control_passes;
        CHECK(passed.guard.tick(static_cast<std::uint32_t>(second) * 1000, passed.health) == Next::GoOn);
    }
    ++passed.health.control_passes;
    passed.guard.prepare_restart(60'000, passed.health);
    CHECK(passed.stored_outcome(ReturnReason::None) == Outcome::Confirmed);
    CHECK(passed.slots.done == Calls{"confirm"});

    for (const SlotState state : {SlotState::OnTrial, SlotState::New}) {
        Start early;
        early.put_record(Outcome::Pending);
        CHECK(early.run(kNew, state, SlotState::Confirmed) == Next::GoOn);
        early.guard.prepare_restart(1000, early.health);
        CHECK(early.stored_outcome(ReturnReason::User) == Outcome::Returned);
        CHECK(early.guard.last()->is_seen);
        CHECK(early.slots.done == Calls{"leave"});
    }
}

TEST_CASE("trial: the owner goes back") {
    Start start;
    start.put_record(Outcome::Pending);
    CHECK(start.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    CHECK(go_back({}, start.slots, start.guard));
    CHECK(start.stored_outcome(ReturnReason::User) == Outcome::Returned);
    CHECK(start.guard.last()->is_seen);
    CHECK(start.slots.done == Calls{"leave"});
    CHECK(start.guard.end_trial() == Next::GoOn);

    Start alone;  // the version before is damaged
    alone.put_record(Outcome::Pending);
    CHECK(alone.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    alone.slots.works = 0;
    CHECK_FALSE(go_back({}, alone.slots, alone.guard));
    CHECK_FALSE(alone.guard.is_on_trial());
    CHECK(alone.stored_outcome(ReturnReason::User) == Outcome::Kept);
    CHECK(alone.guard.last()->is_seen);  // the owner wanted it, so no notice
}

TEST_CASE("trial: the flash refuses the confirmation") {
    Start start;
    start.put_record(Outcome::Pending);
    CHECK(start.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    start.slots.works = 0;
    CHECK(start.finish_trial() == Next::GoOn);
    CHECK(start.slots.done == Calls{"confirm", "confirm"});
    CHECK_FALSE(start.guard.is_on_trial());
}

}  // namespace
