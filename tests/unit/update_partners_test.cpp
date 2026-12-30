// Boiler and room temperature that are gone after an update: told, but no reason to go back (F08, section 5, point 4).
#include <doctest/doctest.h>

#include <array>

#include "update_start.h"

namespace {

using namespace ot3::update;
using ot3::test::kNew;
using ot3::test::kOld;
using ot3::test::Start;

/// A trial that passes; who had answered before the update, and who does not now.
struct Partnered : Start {
    Partnered(const Partners& before, const Partners& answering) {
        REQUIRE(guard.start(kOld, 0, 0) == Next::GoOn);
        REQUIRE(guard.announce(kNew, {.partners = before}));
        health.answering = answering;
        CHECK(run(kNew, SlotState::OnTrial, SlotState::Confirmed) == Next::GoOn);
    }
    [[nodiscard]] UpdateRecord stored() {
        UpdateRecord record;
        REQUIRE(store.load(record));
        return record;
    }
};

TEST_CASE("confirmation: tells who had answered before the update and does not now, and does not go back for it") {
    constexpr std::array<Partners, 4> kAll = {
        {{}, {.boiler = true, .room = false}, {.boiler = false, .room = true}, {.boiler = true, .room = true}}};
    for (const Partners& before : kAll) {
        for (const Partners& answering : kAll) {
            Partnered start(before, answering);
            CHECK(start.finish_trial() == Next::GoOn);
            CHECK(start.stored_outcome(ReturnReason::None) == Outcome::Confirmed);
            const UpdateRecord record = start.stored();
            CHECK(record.lost.boiler == (before.boiler && !answering.boiler));
            CHECK(record.lost.room == (before.room && !answering.room));
            CHECK(record.is_seen != has_any(record.lost));
        }
    }
}

TEST_CASE("confirmation: who answers again goes out of the notice for good, and closing it works") {
    constexpr Partners kBoth{.boiler = true, .room = true};
    Partnered start(kBoth, {});
    CHECK(start.finish_trial() == Next::GoOn);
    const std::size_t writes = start.storage.written.size();
    start.guard.note_answering({});
    CHECK(start.storage.written.size() == writes);
    start.guard.note_answering({.boiler = true, .room = false});
    start.guard.note_answering({.boiler = true, .room = false});
    start.guard.note_answering({});
    CHECK(start.storage.written.size() == writes + 1);
    CHECK_FALSE(start.stored().lost.boiler);
    CHECK(start.stored().lost.room);
    CHECK_FALSE(start.stored().is_seen);

    VersionGuard later(start.slots, start.store);  // the next start
    start.slots.running = SlotState::Confirmed;
    CHECK(later.start(kNew, 0, 0) == Next::GoOn);
    CHECK(later.last()->lost.room);
    later.note_answering(kBoth);
    CHECK_FALSE(has_any(start.stored().lost));
    CHECK(start.stored().is_seen);

    Partnered closed(kBoth, {});
    CHECK(closed.finish_trial() == Next::GoOn);
    closed.guard.close_notice();
    CHECK(closed.stored().is_seen);
}

TEST_CASE("confirmation at a wanted restart: the same") {
    Partnered start({.boiler = true, .room = false}, {.boiler = false, .room = true});
    for (std::uint32_t second = 0; second < 60; ++second) {
        ++start.health.control_passes;
        start.health.is_connected = false;
        CHECK(start.guard.tick(second * 1000, start.health) == Next::GoOn);
    }
    start.health.is_connected = true;
    ++start.health.control_passes;
    start.guard.prepare_restart(60'000, start.health);
    CHECK(start.stored().outcome == Outcome::Confirmed);
    CHECK(start.stored().lost.boiler);
}

}  // namespace
