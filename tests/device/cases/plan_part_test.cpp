// Schedule and hold on the device: storage, main loop, screen. Their rules are tested in core/.
#include "plan_part.h"

#include <doctest/doctest.h>

#include <array>

#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "time_service.h"

namespace {

using ot3::app::NvsStorage;
using ot3::app::PlanPart;
using ot3::schedule::HoldMode;
using ot3::settings::Id;
using ot3::settings::Refusal;
using ot3::settings::Settings;

ot3::schedule::Surroundings at(std::uint32_t now_ms) {
    return {.now_ms = now_ms,
            .unix_s = ot3::app::TimeService::unix_time_s(),
            .room_c = 20.0F,
            .room_known = true,
            .on_fallback = false,
            .is_corrected = false,
            .outside_c = 5.0F};
}

void hold_over_a_restart(ot3::sim::FlashFault fault, HoldMode after_restart) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    board.break_flash(fault);
    bool finished = false;
    kernel.start_main([&] {
        Settings values;
        values.set<Id::RoomSp>(20.0F);
        std::array<char, NvsStorage::kTextBufferBytes> buffer{};
        NvsStorage closed(buffer);  // never opened
        NvsStorage stored(buffer);
        CHECK(stored.open("ot-thermostat") == (fault == ot3::sim::FlashFault::None));
        {
            PlanPart plan(values, {stored, closed}, buffer);
            CHECK(plan.hold() == nullptr);
            const ot3::schedule::HoldRequest boost{.mode = HoldMode::Boost, .temperature_c = 23.0F, .minutes = 60};
            CHECK(plan.request(boost) == Refusal::NoHold);
            plan.start();
            CHECK(plan.request(boost) == Refusal::None);
            plan.pass(at(1'000));
            CHECK(values.get<Id::RoomSp>() == 23.0F);
        }
        PlanPart plan(values, {stored, closed}, buffer);
        plan.start();
        plan.pass(at(1'000));
        REQUIRE(plan.hold() != nullptr);
        CHECK(plan.hold()->mode() == after_restart);
        plan.set_setpoint(21.5F);
        plan.pass(at(2'000));
        CHECK(plan.hold()->mode() == HoldMode::Off);
        CHECK(values.get<Id::RoomSp>() == 21.5F);
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(1'000);
    CHECK(finished);
}

}  // namespace

TEST_CASE("a hold goes on after a restart, and a setpoint of the user ends it") {
    hold_over_a_restart(ot3::sim::FlashFault::None, HoldMode::Boost);
}

TEST_CASE("without a storage a hold works too, but ends with the restart") {
    hold_over_a_restart(ot3::sim::FlashFault::Open, HoldMode::Off);
}
