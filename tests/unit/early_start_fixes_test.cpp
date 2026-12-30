#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>

#include "ot3/schedule_deviations.h"
#include "ot3/sensor_fallback.h"
#include "ot3/settings_requests.h"
#include "schedule_house.h"
#include "settings_original.h"

/// The corrections of the early start: with each of them the right thing happens, without it (all others
/// on) not.
namespace {

using namespace ot3::test;
using ot3::control::FallbackState;
using ot3::schedule::ScheduleDeviations;
using ot3::settings::Id;

/// Runs to a time on Monday, beginning before the point of 06:00.
void run_to(House& house, std::int64_t second_of_day) {
    house.run_until(kMonday + second_of_day);
}

constexpr std::int64_t kBefore6 = kMonday + (5 * kHour) + (50 * kMinute);

/// At 30 minutes per kelvin and 19.5 degrees in the room the early start for 08:00 is at 07:15.
constexpr const char* kWarmAt8 = R"({"mo":[{"t":"00:00","v":18},{"t":"08:00","v":21}]})";

/// As the point of 00:00 has left it.
void prepare(House& house) {
    house.settings.set<Id::OptStart>(true);
    house.set_room(18.0F);
}

void prepare_warm_up(House& house) {
    prepare(house);
    house.room_c = 19.5F;
    run_to(house, (7 * kHour) + (20 * kMinute));
    CHECK(house.room_setpoint() == 21.0F);
}

/// The rate in use and in the setting.
void check_rate(const House& house, float in_use, float stored) {
    CHECK(house.minutes_per_k() == in_use);
    CHECK(house.settings.get<Id::LearnM0>() == stored);
}

TEST_CASE("B185: a learned rate that is reset or restored counts at once and outlasts the hourly save") {
    for (const bool fixed : {true, false}) {
        for (const float restored : {0.0F, 60.0F}) {
            CAPTURE(fixed);
            CAPTURE(restored);
            const ScheduleDeviations fixes =
                fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::learned_values_follow_settings);
            House house(fixes, kBefore6, kWarmAt8);
            house.settings.set<Id::LearnM0>(45.0F);
            house.restart(0);
            house.run(kMinute);
            float wanted = restored;
            if (restored == 0.0F) {
                ot3::settings::reset_to_defaults(house.settings);
                wanted = 30.0F;
            } else {
                CHECK(ot3::settings::restore_backup(house.settings, R"({"learnM0":60})", {}).skipped.none());
            }
            house.run(kMinute);
            check_rate(house, fixed ? wanted : 45.0F, wanted);
            house.run(kHour);
            check_rate(house, fixed ? wanted : 45.0F, fixed ? wanted : 45.0F);
        }
    }
}

TEST_CASE("B185: a reset or a restore to the value of the setting undoes what was learned since the hourly save") {
    for (const bool fixed : {true, false}) {
        for (const float stored : {30.0F, 60.0F}) {
            CAPTURE(fixed);
            CAPTURE(stored);
            const ScheduleDeviations fixes =
                fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::learned_values_follow_settings);
            House house(fixes, kBefore6, kWarmAt8);
            house.settings.set<Id::LearnM0>(stored);
            house.restart(0);
            prepare_warm_up(house);
            house.room_c = 21.0F;
            house.run(kMinute);
            const float learned = house.minutes_per_k();
            check_rate(house, learned, stored);
            REQUIRE(learned < stored - 1.0F);
            if (stored == 30.0F) {
                ot3::settings::reset_to_defaults(house.settings);
            } else {
                CHECK(ot3::settings::restore_backup(house.settings, R"({"learnM0":60})", {}).skipped.none());
            }
            house.run(kMinute);
            check_rate(house, fixed ? stored : learned, stored);
            house.run(kHour);
            check_rate(house, fixed ? stored : learned, fixed ? stored : learned);
        }
    }
}

TEST_CASE("B185: a restored backup without a learned rate leaves the one in use") {
    House house({}, kBefore6, kWarmAt8);
    prepare_warm_up(house);
    house.room_c = 21.0F;
    house.run(kMinute);
    const float learned = house.minutes_per_k();
    REQUIRE(learned < 29.0F);
    CHECK(ot3::settings::restore_backup(house.settings, R"({"pidKp":15})", {}).skipped.none());
    house.run(kMinute);
    CHECK(house.minutes_per_k() == learned);
}

TEST_CASE("\"Reset learned values\" also forgets the rate in use without the correction of B185") {
    House house(all_but(&ScheduleDeviations::learned_values_follow_settings), kBefore6, kWarmAt8);
    house.settings.set<Id::LearnM0>(45.0F);
    house.restart(0);
    house.forget_learned_rate();
    house.run(kHour + kMinute);
    check_rate(house, 30.0F, 30.0F);
}

TEST_CASE("B33: a setpoint that is lowered during an early start stays until the point") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        const ScheduleDeviations fixes =
            fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::one_early_start_per_point);
        House house(fixes, kBefore6, kWarmAt8);
        prepare_warm_up(house);
        house.set_room(17.0F);
        run_to(house, (7 * kHour) + (59 * kMinute));
        CHECK(house.room_setpoint() == (fixed ? 17.0F : 21.0F));
        run_to(house, (8 * kHour) + kMinute);
        CHECK(house.room_setpoint() == 21.0F);
    }
}

TEST_CASE("B33: a new upper limit does not bring the early start back") {
    House house({}, kBefore6, kWarmAt8);
    prepare_warm_up(house);
    house.set_room(17.0F);
    house.run(kMinute);
    house.settings.set<Id::RoomSpMax>(20);
    run_to(house, (7 * kHour) + (59 * kMinute));
    CHECK(house.room_setpoint() == 17.0F);
    run_to(house, (8 * kHour) + kMinute);
    CHECK(house.room_setpoint() == 20.0F);
}

TEST_CASE("B33: another point may start early again as soon as the running early start has ended") {
    House house({}, kBefore6, kWarmAt8);
    prepare_warm_up(house);
    REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"00:00","v":18},{"t":"08:00","v":23}]})"));
    house.run(kMinute + 20);
    CHECK(house.room_setpoint() == 21.0F);  // it keeps its target, as in the original
    house.set_room(18.0F);                  // this ends it
    house.run(kMinute + 20);
    CHECK(house.room_setpoint() == 23.0F);
}

/// 17 degrees at 04:00, when the early start for 21 at 06:00 begins. It gets warmer by 1 K in 30 minutes. From 04:30
/// on the value in use comes from another sensor or is corrected, and shows `warmer_k` more.
float rate_after_another_sensor(float warmer_k, const FallbackState& before, const FallbackState& after) {
    House house({}, kMonday + (3 * kHour), R"({"mo":[{"t":"00:00","v":17},{"t":"06:00","v":21}]})");
    house.settings.set<Id::OptStart>(true);
    house.set_room(17.0F);
    house.room_c = 17.0F;
    run_to(house, (3 * kHour) + (59 * kMinute));
    CHECK(house.room_setpoint() == 17.0F);
    for (int minute = 0; minute < 120; ++minute) {
        const bool is_other = minute >= 30;
        const FallbackState& fallback = is_other ? after : before;
        house.on_fallback = fallback.active;
        house.is_corrected = fallback.is_corrected;
        house.room_c = 17.0F + (static_cast<float>(minute) / 30.0F) + (is_other ? warmer_k : 0.0F);
        run_to(house, (4 * kHour) + ((minute + 1) * kMinute));
        CHECK((minute == 0 || house.room_setpoint() == 21.0F));  // started early, whatever measures the room
    }
    return house.minutes_per_k();
}

TEST_CASE("F01: an early start in which the built-in sensor takes over teaches nothing, and goes on") {
    CHECK(rate_after_another_sensor(2.0F, {}, {.active = true}) == 30.0F);
    CHECK(rate_after_another_sensor(3.5F, {}, {.active = true}) == 30.0F);
    // A change that is no fallback: as in the original.
    CHECK(rate_after_another_sensor(2.0F, {}, {}) == doctest::Approx(27.0).epsilon(0.02));
}

TEST_CASE("F01: an early start in which the difference of the sensors becomes known teaches nothing either") {
    const FallbackState uncorrected{.active = true};
    const FallbackState corrected{.active = true, .is_corrected = true};
    CHECK(rate_after_another_sensor(2.0F, uncorrected, corrected) == 30.0F);
    CHECK(rate_after_another_sensor(2.0F, corrected, corrected) == doctest::Approx(27.0).epsilon(0.02));
}

TEST_CASE("B60: an early start for a value above the limit begins as late as one for the limit") {
    House house({}, kBefore6, R"({"mo":[{"t":"00:00","v":18},{"t":"08:00","v":25}]})");
    prepare(house);
    house.room_c = 19.5F;
    house.settings.set<Id::RoomSpMax>(20);  // half a kelvin to go: 15 minutes
    run_to(house, (7 * kHour) + (44 * kMinute));
    CHECK(house.room_setpoint() == 18.0F);
    run_to(house, (7 * kHour) + (46 * kMinute));
    CHECK(house.room_setpoint() == 20.0F);
}

TEST_CASE("B34: no early start before the first room value") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        const ScheduleDeviations fixes =
            fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::early_start_needs_room_value);
        House house(fixes, kBefore6, kWarmAt8);
        prepare(house);
        house.room_known = false;
        house.room_c = 19.5F;
        run_to(house, 6 * kHour);
        CHECK(house.room_setpoint() == (fixed ? 18.0F : 21.0F));
        house.room_known = true;
        run_to(house, (7 * kHour) + (14 * kMinute));
        CHECK(house.room_setpoint() == (fixed ? 18.0F : 21.0F));
        run_to(house, (7 * kHour) + (16 * kMinute));
        CHECK(house.room_setpoint() == 21.0F);
    }
}

TEST_CASE("B34: without a room value the point itself comes at its time") {
    House house({}, kBefore6, kWarmAt8);
    prepare(house);
    house.room_known = false;
    run_to(house, (8 * kHour) - 5);
    CHECK(house.room_setpoint() == 18.0F);
    run_to(house, (8 * kHour) + 25);
    CHECK(house.room_setpoint() == 21.0F);
}

}  // namespace
