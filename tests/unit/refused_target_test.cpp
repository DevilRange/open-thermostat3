// The storage refuses a target, a hold or everything for a while: after a power cut there is a hold with its own
// target, or none with a target that was set without one.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string_view>

#include "plan_in_memory.h"
#include "plan_unit.h"
#include "schedule_house.h"

namespace {

using namespace ot3::test;
using ot3::schedule::HoldMode;

constexpr std::int64_t kNine = kMonday + (9 * kHour);
constexpr int kMoreThanAll = 40;
constexpr std::initializer_list<const char*> kKeys = {"mode", "temp",   "revert",   "until",   "start",
                                                      "pend", "roomSp", "holdLeft", "pointAt", "pointValue"};

/// `key`: this one, or everything.
void refuse(PlanInMemory& flash, std::string_view key) {
    for (const char* name : kKeys) {
        if (key == "everything" || key == name) {
            flash.broken_keys.insert(name);
            flash.ours.broken_keys.insert(name);
            flash.settings.broken_keys.insert(name);
        }
    }
}
void take_all(PlanInMemory& flash) {
    flash.broken_keys.clear();
    flash.ours.broken_keys.clear();
    flash.settings.broken_keys.clear();
}

/// What a unit does that gets its power back two minutes later.
State after_restart(PlanInMemory& flash, const PlanUnit& before) {
    take_all(flash);
    PlanUnit restarted(flash, {}, before.clock_s() + (2 * kMinute));
    restarted.run(30);
    return {restarted.mode(), restarted.target_c()};
}

bool is_one_of(const State& state, std::initializer_list<State> allowed) {
    return std::ranges::find(allowed, state) != allowed.end();
}

TEST_CASE("a target that the storage has refused is not taken for a stored one by the next hold") {
    constexpr State kOldHold{HoldMode::Boost, 21.3F};
    constexpr State kChosen{HoldMode::Off, 18.5F};
    constexpr State kNewHold{HoldMode::Away, 16.0F};
    for (const bool still_refused : {true, false}) {
        for (int writes = 0; writes <= kMoreThanAll; ++writes) {
            CAPTURE(still_refused);
            CAPTURE(writes);
            PlanInMemory flash;
            fill(flash, false);
            PlanUnit unit(flash, {}, kNine);
            unit.set_room(19.3F);
            unit.request(HoldMode::Boost, 300);
            unit.run(kMinute);
            refuse(flash, "roomSp");
            unit.set_room(18.5F);
            unit.run(6);
            if (!still_refused) {
                take_all(flash);
            }
            unit.cut_after(writes);
            unit.request(HoldMode::Away);
            unit.run(10);
            unit.cut_after(0);
            const State state = after_restart(flash, unit);
            CAPTURE(state.target_c);
            CHECK((still_refused ? state == kOldHold : is_one_of(state, {kOldHold, kChosen, kNewHold})));
            CHECK((still_refused || writes < kMoreThanAll || state == kNewHold));
        }
    }
}

/// 18.5 degrees and then a boost, while the storage takes nothing for a minute, or takes all but one entry.
void boost_while_refused(PlanInMemory& flash, PlanUnit& unit, std::string_view key) {
    unit.run(kMinute);
    refuse(flash, key);
    unit.set_room(18.5F);
    unit.run(6);
    unit.request(HoldMode::Boost, 300);
    unit.run(kMinute);
    take_all(flash);
}

TEST_CASE("the target of a boost is never stored without the boost, also when there is space again") {
    constexpr State kBefore{HoldMode::Off, 20.0F};
    constexpr State kChosen{HoldMode::Off, 18.5F};
    constexpr State kBoost{HoldMode::Boost, 20.5F};
    for (const char* key : {"everything", "mode", "temp", "until", "roomSp", "holdLeft"}) {
        for (int writes = 0; writes <= kMoreThanAll; ++writes) {
            CAPTURE(key);
            CAPTURE(writes);
            PlanInMemory flash;
            fill(flash, false);
            PlanUnit unit(flash, {}, kNine);
            boost_while_refused(flash, unit, key);
            CHECK(is_one_of(State{unit.mode(), unit.target_c()}, {kBoost}));
            unit.cut_after(writes);
            unit.run(kHour + kMinute);
            CHECK(unit.is_stored());
            unit.cut_after(0);
            const State state = after_restart(flash, unit);
            CAPTURE(state.target_c);
            CHECK(is_one_of(state, {kBefore, kChosen, kBoost}));
            CHECK((writes < kMoreThanAll || state == kBoost));
        }
    }
}

TEST_CASE("the hourly try of the settings does not store the target of a hold that is not stored") {
    for (std::int64_t minutes = 0; minutes <= 20; ++minutes) {
        CAPTURE(minutes);
        PlanInMemory flash;
        fill(flash, false);
        PlanUnit unit(flash, {}, kNine);
        unit.run(kMinute);
        refuse(flash, "everything");
        unit.set_room(18.5F);
        unit.run(50 * kMinute);
        unit.request(HoldMode::Boost, 300);
        unit.run(kMinute);
        take_all(flash);
        unit.run(minutes * kMinute);  // the settings are tried after 9 of them, the hold after 14
        unit.cut_after(0);
        const State state = after_restart(flash, unit);
        CAPTURE(state.target_c);
        CHECK(is_one_of(state, {{HoldMode::Off, 20.0F}, {HoldMode::Boost, 20.5F}}));
        CHECK((minutes < 20 || state.mode == HoldMode::Boost));
    }
}

TEST_CASE("the end of a hold that was never stored stores the target from before it") {
    PlanInMemory flash;
    fill(flash, false);
    PlanUnit unit(flash, {}, kNine);
    unit.run(kMinute);
    refuse(flash, "everything");
    unit.set_room(18.5F);
    unit.run(6);
    unit.request(HoldMode::Away, 0, 18.5F);  // the same target, so its end changes nothing in use
    unit.run(kMinute);
    CHECK_FALSE(unit.is_stored());
    take_all(flash);
    unit.request(HoldMode::Off);
    CHECK(unit.is_stored());
    CHECK_FALSE(unit.is_target_refused());
    unit.cut_after(0);
    CHECK(after_restart(flash, unit) == State{HoldMode::Off, 18.5F});
}

TEST_CASE("a point with the target that is in use, but was refused, stores it") {
    PlanInMemory flash;
    fill(flash, true);
    flash.settings.put("roomSp", 18.0F);
    PlanUnit unit(flash, {}, kMonday + (6 * kHour) - kMinute);
    unit.set_schedule(R"({"mo":[{"t":"06:00","v":22}]})");
    unit.run(1);
    refuse(flash, "roomSp");
    unit.set_room(22.0F);
    unit.run(10);
    CHECK(unit.is_target_refused());
    take_all(flash);
    unit.run(kMinute);
    CHECK_FALSE(unit.is_target_refused());
    unit.cut_after(0);
    CHECK(after_restart(flash, unit) == State{HoldMode::Off, 22.0F});
}

TEST_CASE("a point that a new schedule brings during a hold that is not stored is not taken for applied") {
    PlanInMemory flash;
    fill(flash, true);
    PlanUnit unit(flash, {}, kNine);
    unit.run(kMinute);
    refuse(flash, "mode");
    unit.request(HoldMode::Boost, 300);
    unit.set_schedule(R"({"mo":[{"t":"06:00","v":19},{"t":"22:00","v":16}]})");
    unit.run(kMinute);
    CHECK(unit.mode() == HoldMode::Boost);
    unit.cut_after(0);
    CHECK(after_restart(flash, unit) == State{HoldMode::Off, 19.0F});
}

}  // namespace
