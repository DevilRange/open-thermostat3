#include <doctest/doctest.h>

#include <array>
#include <initializer_list>
#include <random>
#include <vector>

#include "original_behaviour.h"
#include "ot3/legionella_run.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::only;
using Check = LegionellaRun::Check;

constexpr std::uint32_t kMinuteMs = 60'000;
constexpr HotWaterAbilities kTank{.has_tank = true, .setpoint_writable = true, .highest_setpoint_c = 65};
constexpr LocalTime kDue{.valid = true, .weekday = 6, .hour = 2, .day_of_year = 8};

LegionellaRun with_program(const Deviations& deviations = {}) {
    LegionellaRun legionella(deviations);
    legionella.apply({.legionella_boost = true, .legionella_weekday = 6});
    return legionella;
}

TEST_CASE("legionella: once a week") {
    LegionellaRun legionella = with_program();
    CHECK(legionella.check(1000, kDue, kTank) == Check::Due);
    CHECK(legionella.check(1000 + kMinuteMs, kDue, kTank) == Check::Nothing);
    LocalTime next_week = kDue;
    next_week.day_of_year += 7;
    CHECK(legionella.check(1000 + (70 * kMinuteMs), next_week, kTank) == Check::Due);
}

TEST_CASE("legionella: looked at once a minute") {
    LegionellaRun legionella = with_program();
    CHECK(legionella.check(1000, {}, kTank) == Check::Nothing);
    CHECK(legionella.check(60'999, kDue, kTank) == Check::Nothing);
    CHECK(legionella.check(61'000, kDue, kTank) == Check::Due);
}

TEST_CASE("legionella: every condition is needed") {
    LocalTime wrong_day = kDue;
    wrong_day.weekday = 5;
    LocalTime wrong_hour = kDue;
    wrong_hour.hour = 3;
    LocalTime no_clock = kDue;
    no_clock.valid = false;
    for (const LocalTime& time : {wrong_day, wrong_hour, no_clock}) {
        CHECK(with_program().check(1000, time, kTank) == Check::Nothing);
    }
    const HotWaterAbilities no_tank{.has_tank = false, .setpoint_writable = true, .highest_setpoint_c = 65};
    CHECK(with_program().check(1000, kDue, no_tank) == Check::Nothing);
    CHECK(LegionellaRun(Deviations{}).check(1000, kDue, kTank) == Check::Nothing);
}

TEST_CASE("legionella: a boiler that cannot do it is asked once a day") {
    for (const HotWaterAbilities& boiler :
         {HotWaterAbilities{.has_tank = true, .setpoint_writable = false, .highest_setpoint_c = 65},
          HotWaterAbilities{.has_tank = true, .setpoint_writable = true, .highest_setpoint_c = 59}}) {
        LegionellaRun legionella = with_program();
        CHECK(legionella.check(1000, kDue, boiler) == Check::RefusedByBoiler);
        CHECK(legionella.check(1000 + kMinuteMs, kDue, boiler) == Check::Nothing);
    }
    const HotWaterAbilities just_enough{.has_tank = true, .setpoint_writable = true, .highest_setpoint_c = 60};
    CHECK(with_program().check(1000, kDue, just_enough) == Check::Due);
}

TEST_CASE("B08: from day 128 on the original starts the run again every minute") {
    LocalTime late = kDue;
    for (const std::uint16_t day : {std::uint16_t{127}, std::uint16_t{128}, std::uint16_t{365}}) {
        CAPTURE(day);
        late.day_of_year = day;
        LegionellaRun original = with_program(as_the_original());
        CHECK(original.check(1000, late, kTank) == Check::Due);
        CHECK(original.check(1000 + kMinuteMs, late, kTank) == (day > 127 ? Check::Due : Check::Nothing));
        LegionellaRun fixed = with_program(only(&Deviations::legionella_day_fits));
        CHECK(fixed.check(1000, late, kTank) == Check::Due);
        CHECK(fixed.check(1000 + kMinuteMs, late, kTank) == Check::Nothing);
    }
}

/// Runs whole weeks, one check a minute, from Sunday, day 0. The run is chosen for Saturday, day 6.
class Weeks {
public:
    explicit Weeks(const Deviations& deviations) : legionella_(with_program(deviations)) {}

    void run_until(int day, int hour, int minute, const HotWaterAbilities& boiler) {
        for (const int end = (((day * 24) + hour) * 60) + minute; minute_ < end; ++minute_) {
            const int today = minute_ / (24 * 60);
            const LocalTime time{.valid = true,
                                 .weekday = static_cast<std::uint8_t>(today % 7),
                                 .hour = static_cast<std::uint8_t>(minute_ / 60 % 24),
                                 .day_of_year = static_cast<std::uint16_t>(today)};
            const Check check = legionella_.check(static_cast<std::uint32_t>(minute_) * kMinuteMs, time, boiler);
            if (check == Check::Due) {
                runs.push_back(minute_);
            }
        }
    }
    [[nodiscard]] LegionellaRun& legionella() { return legionella_; }

    std::vector<int> runs;  // in minutes since the start

private:
    LegionellaRun legionella_;
    int minute_ = 0;
};

constexpr int at(int day, int hour, int minute) {
    return (((day * 24) + hour) * 60) + minute;
}

constexpr HotWaterAbilities kLost{
    .is_lost = true, .has_tank = true, .setpoint_writable = true, .highest_setpoint_c = 65};

const std::initializer_list<Deviations> kAloneAndWithAll = {only(&Deviations::legionella_waits_for_boiler),
                                                            Deviations{}};

TEST_CASE("B147: the run waits for the boiler, or is made up the next night on which it is there") {
    struct Row {
        std::array<int, 3> back;  // the boiler is away from 01:50 on day 6
        std::vector<int> runs;
    };
    const std::vector<Row> rows = {
        {{6, 2, 20}, {at(6, 2, 20), at(13, 2, 0), at(20, 2, 0)}},
        {{6, 9, 0}, {at(7, 2, 0), at(13, 2, 0), at(20, 2, 0)}},
        {{16, 9, 0}, {at(17, 2, 0), at(20, 2, 0)}},
    };
    for (const Deviations& deviations : kAloneAndWithAll) {
        for (const Row& row : rows) {
            Weeks weeks(deviations);
            Weeks original(as_the_original());
            for (Weeks* const each : {&weeks, &original}) {
                each->run_until(6, 1, 50, kTank);
                each->run_until(row.back[0], row.back[1], row.back[2], kLost);
                each->run_until(22, 0, 0, kTank);
            }
            CHECK(weeks.runs == row.runs);
            CHECK(original.runs == std::vector{at(6, 2, 0), at(13, 2, 0), at(20, 2, 0)});
        }
    }
}

TEST_CASE("B147: a run that is owed ends with a refusal and with another program, not with other settings") {
    const HotWaterAbilities at_most_55{.has_tank = true, .setpoint_writable = true, .highest_setpoint_c = 55};
    for (const Deviations& deviations : kAloneAndWithAll) {
        for (const HotWaterSettings& changed : {HotWaterSettings{.legionella_boost = false, .legionella_weekday = 6},
                                                HotWaterSettings{.legionella_boost = true, .legionella_weekday = 4}}) {
            Weeks weeks(deviations);
            weeks.run_until(6, 9, 0, kLost);
            weeks.legionella().apply(changed);
            weeks.legionella().apply({.legionella_boost = true, .legionella_weekday = 6});
            weeks.run_until(9, 0, 0, kTank);
            CHECK(weeks.runs.empty());
        }
        Weeks refused(deviations);
        refused.run_until(6, 9, 0, kLost);
        refused.run_until(7, 9, 0, at_most_55);
        refused.run_until(9, 0, 0, kTank);
        CHECK(refused.runs.empty());

        Weeks other_setting(deviations);
        other_setting.run_until(6, 9, 0, kLost);
        other_setting.legionella().apply({.setpoint_c = 45.0F, .legionella_boost = true, .legionella_weekday = 6});
        other_setting.run_until(9, 0, 0, kTank);
        CHECK(other_setting.runs == std::vector{at(7, 2, 0)});
    }
}

TEST_CASE("B147: a boiler that has not answered since the start owes the run too, once it has told of its tank") {
    const HotWaterAbilities never_answered{.is_lost = true};
    const HotWaterAbilities just_back{.is_lost = false};
    for (const Deviations& deviations : kAloneAndWithAll) {
        Weeks weeks(deviations);
        weeks.run_until(7, 2, 5, never_answered);
        weeks.run_until(7, 2, 7, just_back);
        weeks.run_until(9, 0, 0, kTank);
        CHECK(weeks.runs == std::vector{at(7, 2, 7)});
    }
}

TEST_CASE("B147: nothing changes as long as the boiler is there in the hour of the run") {
    constexpr int kSeeds = 50;
    for (const Deviations& deviations : kAloneAndWithAll) {
        for (int seed = 0; seed < kSeeds; ++seed) {
            std::mt19937 random(static_cast<std::uint32_t>(seed));
            Weeks weeks(deviations);
            Weeks original(as_the_original());
            for (int day = 0; day < 28; ++day) {
                const bool is_the_day = day % 7 == 6;
                const int away_hour = static_cast<int>(random() % 24);
                const bool is_away = random() % 2 == 0 && !(is_the_day && away_hour <= 2);
                for (Weeks* const each : {&weeks, &original}) {
                    each->run_until(day, away_hour, 0, kTank);
                    each->run_until(day, 23, 59, is_away ? kLost : kTank);
                }
            }
            CHECK(weeks.runs == original.runs);
            CHECK(weeks.runs.size() == 4);
        }
    }
}

}  // namespace
