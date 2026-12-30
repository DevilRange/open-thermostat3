#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "ot3/schedule_deviations.h"
#include "plan_unit.h"
#include "schedule_house.h"
#include "settings_original.h"

/// A hold while the limits of the room setpoint change, or are the wrong way round.
namespace {

using namespace ot3::test;
using ot3::schedule::HoldMode;
using ot3::schedule::ScheduleDeviations;
using ot3::settings::Id;
using ot3::settings::Refusal;

TEST_CASE("B60: a hold whose setpoint is moved by new limits goes on and puts the right setpoint back") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::setpoint_within_limits),
                    kMonday + (9 * kHour), "{}");
        CHECK(house.request(R"({"mode":"away","minutes":60})") == Refusal::None);
        house.run(kMinute);
        house.settings.set<Id::RoomSpMin>(18);
        house.settings.set<Id::RoomSp>(18.0F);  // what save_config does with the new limit
        house.run(kMinute);
        CHECK(house.hold().mode() == (fixed ? HoldMode::Away : HoldMode::Off));
        house.settings.set<Id::RoomSpMin>(10);
        house.run(kHour);
        CHECK(house.hold().mode() == HoldMode::Off);
        CHECK(house.room_setpoint() == (fixed ? 21.0F : 18.0F));
    }
}

TEST_CASE("B60: swapped limits, and the user chooses the lower one as it is stored: the hold ends") {
    House house({}, kMonday + (9 * kHour), "{}");
    house.settings.set<Id::RoomSpMin>(25);
    house.settings.set<Id::RoomSpMax>(15);
    CHECK(house.request(R"({"mode":"away","temp":17})") == Refusal::None);
    house.run(kMinute);
    CHECK(house.hold().mode() == HoldMode::Away);
    CHECK(house.room_setpoint() == 17.0F);
    house.settings.set<Id::RoomSp>(25.0F);  // as a backup that is restored
    house.run(kMinute);
    CHECK(house.hold().mode() == HoldMode::Off);
    CHECK(house.room_setpoint() == 25.0F);
}

TEST_CASE("B60: a setpoint of the user and new limits in the same pass: the hold ends") {
    for (const bool limit_first : {true, false}) {
        CAPTURE(limit_first);
        House house({}, kMonday + (9 * kHour), "{}");
        CHECK(house.request(R"({"mode":"away","temp":23})") == Refusal::None);
        house.run(kMinute);
        if (limit_first) {
            house.settings.set<Id::RoomSpMax>(22);
        }
        house.set_room(18.0F);
        house.settings.set<Id::RoomSpMax>(22);
        house.run(kMinute);
        CHECK(house.hold().mode() == HoldMode::Off);
        CHECK(house.room_setpoint() == 18.0F);
    }
}

TEST_CASE("B60: limits the wrong way round count as swapped for a hold and after it") {
    for (const bool fixed : {true, false}) {
        for (const auto& [body, hold_c] : {std::pair(R"({"mode":"boost","minutes":10})", 22.0F),
                                           std::pair(R"({"mode":"away","minutes":10,"temp":19})", 19.0F),
                                           std::pair(R"({"mode":"away","minutes":10})", 18.0F)}) {
            CAPTURE(fixed);
            CAPTURE(body);
            House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::setpoint_within_limits),
                        kMonday + (9 * kHour), "{}");
            house.set_room(20.0F);
            REQUIRE(house.settings.load(Id::RoomSpMin, std::uint8_t{25}));
            REQUIRE(house.settings.load(Id::RoomSpMax, std::uint8_t{18}));
            CHECK(house.request(body) == Refusal::None);
            house.run(kMinute);
            CHECK(house.hold().mode() != HoldMode::Off);
            CHECK(house.room_setpoint() == (fixed ? hold_c : 25.0F));
            house.run(10 * kMinute);
            CHECK(house.hold().mode() == HoldMode::Off);
            CHECK(house.room_setpoint() == (fixed ? 20.0F : 25.0F));
        }
    }
}

TEST_CASE("B60: a new setpoint ends a hold also with limits the wrong way round, as the original could store them") {
    for (const float chosen_c : {18.0F, 25.0F}) {
        CAPTURE(chosen_c);
        House house({}, kMonday + (9 * kHour), "{}");
        CHECK(house.request(R"({"mode":"away","temp":21})") == Refusal::None);
        REQUIRE(house.settings.load(Id::RoomSpMin, std::uint8_t{25}));
        REQUIRE(house.settings.load(Id::RoomSpMax, std::uint8_t{18}));
        house.restart(0);
        house.run(kMinute);
        CHECK(house.hold().mode() == HoldMode::Away);
        house.set_room(chosen_c);
        CHECK(house.hold().mode() == HoldMode::Off);
        CHECK(house.room_setpoint() == chosen_c);
    }
}

/// The original has stored 20 degrees and a hold of two hours with 25, and after that somebody has lowered the highest
/// target there to 22. It moves neither the target nor the hold.
struct HoldAboveTheLimit {
    HoldAboveTheLimit() {
        fill(flash, false);
        PlanUnit unit(flash, {}, clock_s);
        begin_hold(unit);
        flash.settings.put("RoomSpMax", std::uint8_t{22});
        clock_s = unit.clock_s();
    }
    static void begin_hold(PlanUnit& unit) {
        unit.request(HoldMode::Away, 120, 25.0F);
        unit.run(10);
    }
    /// What a restart now would find.
    [[nodiscard]] State restarted(std::int64_t now_s) {
        PlanInMemory copy;
        copy.entries = flash.entries;
        copy.ours.entries = flash.ours.entries;
        copy.settings.entries = flash.settings.entries;
        PlanUnit unit(copy, {}, now_s);
        unit.run(1);
        return {unit.mode(), unit.target_c()};
    }

    PlanInMemory flash;
    std::int64_t clock_s = kMonday + (9 * kHour);
};

TEST_CASE("F11: a start alone limits a stored hold only in use, and the storage keeps the hold and its target") {
    HoldAboveTheLimit from;
    const auto hold = from.flash.entries;
    const auto settings = from.flash.settings.entries;
    PlanUnit unit(from.flash, {}, from.clock_s);
    for (int minute = 0; minute < 60; ++minute) {
        unit.run(kMinute);
        REQUIRE(State{unit.mode(), unit.target_c()} == State{HoldMode::Away, 22.0F});
        REQUIRE(from.flash.entries == hold);
        REQUIRE(from.flash.settings.entries == settings);
    }
    CHECK(from.restarted(unit.clock_s()) == State{HoldMode::Away, 22.0F});
    unit.run(kHour);
    CHECK(State{unit.mode(), unit.target_c()} == State{HoldMode::Off, 20.0F});
    CHECK(from.restarted(unit.clock_s()) == State{HoldMode::Off, 20.0F});
}

TEST_CASE("F11: the limited target of a hold counts and is stored with it as soon as somebody confirms it") {
    const std::vector<std::function<void(PlanUnit&)>> kWays = {
        [](PlanUnit& unit) { unit.save_config(R"({"roomSpMax":30})"); },
        [](PlanUnit& unit) { unit.save_config(R"({"roomSpMin":6})"); },
        [](PlanUnit& unit) { unit.set_room(22.0F); },
    };
    for (const auto& confirm : kWays) {
        HoldAboveTheLimit from;
        PlanUnit unit(from.flash, {}, from.clock_s);
        unit.run(kMinute);
        confirm(unit);
        unit.run(10);
        CHECK(State{unit.mode(), unit.target_c()} == State{HoldMode::Away, 22.0F});
        CHECK(from.flash.number<float>("temp") == 22.0F);
        CHECK(from.flash.settings.number<float>("roomSp") == 22.0F);
        CHECK(from.restarted(unit.clock_s()) == State{HoldMode::Away, 22.0F});
        unit.run(2 * kHour);
        CHECK(from.restarted(unit.clock_s()) == State{HoldMode::Off, 20.0F});
    }
}

TEST_CASE("F11: another order ends or replaces a hold that is limited only in use") {
    struct Case {
        std::function<void(PlanUnit&)> order;
        State wanted;
    };
    const std::vector<Case> cases = {
        {[](PlanUnit& unit) { unit.set_room(19.0F); }, {HoldMode::Off, 19.0F}},
        {[](PlanUnit& unit) { unit.request(HoldMode::Off); }, {HoldMode::Off, 20.0F}},
        {[](PlanUnit& unit) { unit.request(HoldMode::Vacation, 0, 17.0F); }, {HoldMode::Vacation, 17.0F}},
        {[](PlanUnit& unit) { unit.save_config(R"({"roomSpMax":21})"); }, {HoldMode::Away, 21.0F}},
    };
    for (const Case& now : cases) {
        HoldAboveTheLimit from;
        PlanUnit unit(from.flash, {}, from.clock_s);
        unit.run(kMinute);
        now.order(unit);
        unit.run(10);
        CHECK(State{unit.mode(), unit.target_c()} == now.wanted);
        CHECK(from.restarted(unit.clock_s()) == now.wanted);
    }
}

TEST_CASE("a stored hold with another temperature than the stored target, which is within the limits, ends at once") {
    HoldAboveTheLimit from;
    from.flash.settings.put("roomSp", 22.0F);  // a power cut in the original, before it stored the 25
    PlanUnit unit(from.flash, {}, from.clock_s);
    unit.run(1);
    CHECK(State{unit.mode(), unit.target_c()} == State{HoldMode::Off, 22.0F});
}

}  // namespace
