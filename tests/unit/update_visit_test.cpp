// Whether the vendor's version ran since this one did (F11, B2, case 4), as the list of starts and the record tell it.
#include <doctest/doctest.h>

#include "update_start.h"

namespace {

using namespace ot3::update;
using namespace ot3::test;

FileFacts vendors() {
    FileFacts facts = program("3.0.0", 4);
    facts.is_vendors = true;
    return facts;
}

TEST_CASE("away: ours comes back from outside, however the vendor's version left it in the list of starts") {
    for (const SlotState state : {SlotState::New, SlotState::OnTrial, SlotState::None}) {
        CAPTURE(static_cast<int>(state));
        Start leaving;
        CHECK(leaving.run(kOld, SlotState::Confirmed, SlotState::Confirmed) == Next::GoOn);
        CHECK(leaving.guard.announce(vendors(), {}));
        CHECK_FALSE(leaving.guard.was_away());

        VersionGuard back(leaving.slots, leaving.store);
        leaving.slots.running = state;
        leaving.slots.other_facts = vendors();
        CHECK(back.start(kOld, 0, 0) == Next::GoOn);
        CHECK(back.was_away());
        CHECK(back.is_first_start_back());

        VersionGuard later(leaving.slots, leaving.store);  // until the user has answered
        leaving.slots.running = SlotState::Confirmed;
        CHECK(later.start(kOld, 0, 0) == Next::GoOn);
        CHECK(later.was_away());
        CHECK_FALSE(later.is_first_start_back());
        later.note_away_answered();
        CHECK_FALSE(later.was_away());
        CHECK(leaving.store.visit() == Visit::None);
    }
}

TEST_CASE("away: not if the vendor's version did not stay, was not started, or if another one of ours was chosen") {
    for (const SlotState other : {SlotState::Removed, SlotState::New, SlotState::Confirmed}) {
        CAPTURE(static_cast<int>(other));
        Start start;
        CHECK(start.run(kOld, SlotState::Confirmed, SlotState::Confirmed) == Next::GoOn);
        CHECK(start.guard.announce(vendors(), {}));
        VersionGuard again(start.slots, start.store);
        start.slots.other = other;
        CHECK(again.start(kOld, 0, 0) == Next::GoOn);
        CHECK_FALSE(again.was_away());
        CHECK_FALSE(again.is_first_start_back());
        CHECK(start.store.visit() == Visit::None);
    }
    Start refused;
    CHECK(refused.run(kOld, SlotState::Confirmed, SlotState::Confirmed) == Next::GoOn);
    CHECK(refused.guard.announce(vendors(), {}));
    refused.guard.withdraw();
    CHECK(refused.store.visit() == Visit::None);

    Start own;
    CHECK(own.run(kOld, SlotState::Confirmed, SlotState::Confirmed) == Next::GoOn);
    CHECK(own.guard.announce(kNew, {}));
    CHECK(own.store.visit() == Visit::None);
    CHECK(own.run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    CHECK_FALSE(own.guard.was_away());
}

TEST_CASE("away: the first start after every time away, also during a trial and without an answer in between") {
    Start start;
    CHECK(start.run(kNew, SlotState::New, SlotState::Confirmed) == Next::GoOn);
    CHECK(start.guard.is_first_start_back());
    VersionGuard second(start.slots, start.store);  // the trial goes on after a power cut
    start.slots.running = SlotState::OnTrial;
    CHECK(second.start(kNew, 0, 0) == Next::GoOn);
    CHECK_FALSE(second.is_first_start_back());
    CHECK(second.was_away());

    VersionGuard again(start.slots, start.store);  // the vendor's by USB, then ours once more
    start.slots.running = SlotState::New;
    CHECK(again.start(kOld, 0, 0) == Next::GoOn);
    CHECK(again.is_first_start_back());
}

TEST_CASE("away: installed by USB, without anything stored before") {
    Start start;
    CHECK(start.run(kNew, SlotState::New, SlotState::Confirmed) == Next::GoOn);
    CHECK(start.guard.was_away());
    start.storage.put<std::uint8_t>("visit", 9);  // written by a later version
    CHECK_FALSE(start.guard.was_away());
}

}  // namespace
