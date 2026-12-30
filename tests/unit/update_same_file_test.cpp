// The same file installed twice (F08, section 5, point 8). tests/update/ does it on ESP-IDF's own code.
#include <doctest/doctest.h>

#include "update_start.h"

namespace {

using namespace ot3::update;
using namespace ot3::test;
using Calls = std::vector<std::string>;

TEST_CASE("start: the same file in both slots, left once, with a bootloader without trial starts: it stays") {
    for (const bool is_same_file : {true, false}) {
        CAPTURE(is_same_file);
        Start start;
        UpdateRecord record;
        record.from = kOld.version;
        record.to = kOld.version;
        record.build = kOld.build;
        record.outcome = Outcome::Returned;
        record.starts = 3;
        record.reason = ReturnReason::Crash;
        REQUIRE(start.store.save(record));
        start.slots.running = SlotState::New;
        start.slots.other = SlotState::New;
        start.slots.other_facts = is_same_file ? kOld : program("1.4.0", 4);
        CHECK(start.guard.start(kOld, 0, 0) == Next::GoOn);
        // Beside another file it is on trial: somebody has put it in again, or the power went between the note
        // "returned" and the choice of the previous version, and then this start finishes the return.
        CHECK(start.guard.is_on_trial() == !is_same_file);
        CHECK(start.slots.done == (is_same_file ? Calls{"confirm"} : Calls{}));
    }
}

}  // namespace
