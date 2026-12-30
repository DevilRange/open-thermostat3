// B70, B72 and B73 each remove something that holds the flow setpoint back. Alone, in pairs and together they go
// through a night setback with hot water and a cold morning (the three riskiest corrections).
//
// OT3_HOUSE_DAYS=14 also prints what the fixes do to the learned curve and the comfort over that many days.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "hybrid_fixes.h"
#include "hybrid_incidents.h"
#include "hybrid_world.h"

namespace ot3::test {
namespace {

using hybrid::State;
using Deviations = hybrid::HybridDeviations;

constexpr int kHourS = 3600;
constexpr int kDayS = 24 * kHourS;
constexpr float kDayC = 21.0F;
constexpr float kNightC = 17.0F;
constexpr float kMildNightC = 19.0F;

struct Variant {
    std::string name;
    Deviations deviations;
};

/// Bit 0: B70 with B77c, which it needs; bit 1: B72; bit 2: B73; bit 3: B139.
Variant variant(unsigned number) {
    Variant result{"", kHybridOriginal};
    if ((number & 1U) != 0) {
        result.name += "B70 ";
        result.deviations.hot_water_is_no_short_burn = true;
        result.deviations.pause_has_a_maximum = true;
        result.deviations.burn_hold_needs_flame = true;
    }
    if ((number & 2U) != 0) {
        result.name += "B72 ";
        result.deviations.trim_waits_without_request = true;
    }
    if ((number & 4U) != 0) {
        result.name += "B73 ";
        result.deviations.rise_keeps_trim = true;
    }
    if ((number & 8U) != 0) {
        result.name += "B139 ";
        result.deviations.reach_assist_is_temporary = true;
    }
    return result;
}

struct Weather {
    std::string name;
    float mean_c;
    float time_constant_h;  ///< of the house
    float emitter_w = 4'500.0F;
    float sunniest_w = 0.0F;  ///< through the windows; above 0 no day is like the other
};

/// Coldest at 6 in the morning, 11 K warmer in the afternoon.
float outside_at(float mean_c, int second) {
    const float hour = static_cast<float>(second % kDayS) / static_cast<float>(kHourS);
    return mean_c - 5.5F * std::cos((hour - 6.0F) / 24.0F * 6.2831853F);
}

/// Outside temperature and sun. The same days in every run.
class Sky {
public:
    explicit Sky(const Weather& weather) : weather_(weather) {}

    void step(int second, House::Conditions& conditions) {
        if (second % kDayS == 0 && weather_.sunniest_w > 0.0F) {
            warmer_k_ = 0.7F * warmer_k_ + random_.between(-4.0F, 4.0F);
            sun_w_ = random_.one_in(2) ? random_.between(0.0F, weather_.sunniest_w) : 0.0F;
        }
        const int hour = second % kDayS / kHourS;
        conditions.outside_c = outside_at(weather_.mean_c + warmer_k_, second);
        conditions.sun_w = hour >= 10 && hour < 16 ? sun_w_ : 0.0F;
    }

private:
    Weather weather_;
    Random random_{2};
    float warmer_k_ = 0.0F;
    float sun_w_ = 0.0F;
};

/// Showers, and a tap that is opened for 40 s every 7 minutes in the morning and in the evening.
bool hot_water_at(int second) {
    const int minute = second % kDayS / 60;
    const auto within = [minute](int hour, int from_minute, int length) {
        const int start = hour * 60 + from_minute;
        return minute >= start && minute < start + length;
    };
    const bool shower = within(6, 10, 8) || within(6, 40, 6) || within(19, 0, 5) || within(21, 50, 12);
    const bool tap = (within(5, 0, 240) || within(17, 0, 330)) && second % 420 < 40;
    return shower || tap;
}

/// What one day was like, from 6:00 to 22:00, and the night before it.
struct Day {
    float warm_after_h = 99.0F;  ///< from 6:00 until the room is less than 0.3 K too cold
    float warmest_c = 0.0F;
    float highest_flow_c = 0.0F;
    float design_flow_c = 0.0F;            ///< learned, at 22:00
    std::array<float, 3> too_cold_by_k{};  ///< at 7, 9 and 12 o'clock
    int longest_pause_s = 0;               ///< after a short burn, also in the night
    int starts = 0;                        ///< of the burner for heating, with the night
    int own_starts = 0;                    ///< the same, without those that follow hot water
    int burner_s = 0;                      ///< the same
};

constexpr std::array<int, 3> kHoursNoted{7, 9, 12};

class Diary {
public:
    void note(const World& world, int second) {
        const bool pause = world.algorithm.result().decision.state == State::OffLock;
        pause_s_ = pause ? pause_s_ + 1 : 0;
        day_.longest_pause_s = std::max(day_.longest_pause_s, pause_s_);
        const bool burns = world.house.flame() && !world.conditions.hot_water;
        const bool starts = burns && !burned_;
        day_.starts += starts ? 1 : 0;
        day_.own_starts += starts && !after_hot_water_ ? 1 : 0;
        after_hot_water_ = world.conditions.hot_water || (after_hot_water_ && !burns);
        day_.burner_s += burns ? 1 : 0;
        burned_ = burns;
        const int morning_s = second % kDayS - 6 * kHourS;
        if (morning_s < 0 || morning_s >= 16 * kHourS) {
            return;
        }
        const float room = world.house.room_c();
        for (std::size_t i = 0; i < kHoursNoted.size(); ++i) {
            if (second % kDayS == kHoursNoted[i] * kHourS) {
                day_.too_cold_by_k[i] = kDayC - room;
            }
        }
        if (day_.warm_after_h > 90.0F && room > kDayC - 0.3F) {
            day_.warm_after_h = static_cast<float>(morning_s) / static_cast<float>(kHourS);
        }
        day_.warmest_c = std::max(day_.warmest_c, room);
        day_.highest_flow_c = std::max(day_.highest_flow_c, world.flow_c);
        const float learned = world.algorithm.learned().design_flow_c;
        day_.design_flow_c = hybrid::known(learned) ? learned : world.settings.flow_at_design_c;
        if (morning_s == 16 * kHourS - 1) {
            days_.push_back(day_);
            day_ = {};
        }
    }
    [[nodiscard]] const std::vector<Day>& days() const { return days_; }

private:
    Day day_;
    std::vector<Day> days_;
    int pause_s_ = 0;
    bool burned_ = false;
    bool after_hot_water_ = false;
};

/// The settings that the user has chosen.
struct Habit {
    std::string name = "21/17";
    float night_c = kNightC;
    float flow_at_design_c = 55.0F;
    bool adapt_curve = true;
    bool hot_water = true;
};

/// Starts at noon. The first day is not complete.
std::vector<Day> live(const Deviations& deviations, const Weather& weather, int days, const Habit& habit = {}) {
    hybrid::Settings settings;
    settings.adapt_curve = habit.adapt_curve;
    settings.flow_at_design_c = habit.flow_at_design_c;
    World world(settings, deviations, 1000, kDayC);
    world.house.heat_capacity_j_per_k = weather.time_constant_h * 150.0F * 3600.0F;
    world.house.emitter_w = weather.emitter_w;
    world.algorithm.restore({hybrid::kNoValue, 0.0F, hybrid::kNoValue, hybrid::kNoValue, 100.0F});
    Sky sky(weather);
    Diary diary;
    for (int second = kDayS / 2; second < days * kDayS + 22 * kHourS; ++second) {
        const int hour = second % kDayS / kHourS;
        world.inputs.hour = static_cast<std::int8_t>(hour);
        world.inputs.target_c = hour >= 6 && hour < 22 ? kDayC : habit.night_c;
        sky.step(second, world.conditions);
        world.inputs.outside_c = std::round(world.conditions.outside_c * 10.0F) / 10.0F;
        world.conditions.hot_water = habit.hot_water && hot_water_at(second);
        world.pass();
        diary.note(world, second);
    }
    return diary.days();
}

const std::array<Weather, 3> kWeathers = {{
    {"cold, light house", -2.5F, 25.0F},
    {"cold, heavy house", -2.5F, 60.0F},
    {"mild, light house", 6.0F, 25.0F},
}};

TEST_CASE("night setback with hot water and a cold morning: every combination of B70, B72, B73 and B139") {
    constexpr int kDays = 2;
    for (const Weather& weather : kWeathers) {
        const std::vector<Day> original = live(kHybridOriginal, weather, kDays);
        for (unsigned number = 0; number <= 16; ++number) {
            const Variant used = number < 16 ? variant(number) : Variant{"all", Deviations{}};
            CAPTURE(weather.name);
            CAPTURE(used.name);
            const std::vector<Day> run = live(used.deviations, weather, kDays);
            for (std::size_t i = 0; i < run.size(); ++i) {
                CAPTURE(i);
                CHECK(run[i].warmest_c < kDayC + 1.0F);
                CHECK(run[i].warm_after_h <= original[i].warm_after_h + 0.1F);
            }
        }
    }
}

/// All fixes but this one.
Deviations without(HybridFix fix) {
    Deviations result;
    result.*fix = false;
    return result;
}

TEST_CASE("B72, B73 and B139 belong together: two weeks in the cold, heavy house, with all other fixes") {
    constexpr int kDays = 14;
    constexpr float kLargestStepK = 1.0F;
    Deviations used;
    float highest_allowed_c = 60.0F;  // this one shows B139, the two below do not
    float too_cold_at_noon_k = 2.0F;
    float most_own_starts = 5.0F;  // a day; hot water causes 40 more in this house, whatever Hybrid does
    SUBCASE("all three") {}
    SUBCASE("without B72 it is about the same here") {
        used = without(&Deviations::trim_waits_without_request);
    }
    SUBCASE("without B73 the room stays colder, with more starts") {
        used = without(&Deviations::rise_keeps_trim);
        highest_allowed_c = 65.0F;
        too_cold_at_noon_k = 3.5F;
        most_own_starts = 75.0F;
    }
    const std::vector<Day> days = live(used, kWeathers[1], kDays);
    float starts = 0.0F;
    for (std::size_t i = 1; i < days.size(); ++i) {
        CHECK(days[i].design_flow_c <= highest_allowed_c);
        CHECK(std::fabs(days[i].design_flow_c - days[i - 1].design_flow_c) <= kLargestStepK);
        starts += static_cast<float>(days[i].own_starts);
    }
    CHECK(days.back().too_cold_by_k[2] < too_cold_at_noon_k);
    CHECK(starts / static_cast<float>(days.size() - 1) < most_own_starts);
}

TEST_CASE("B72: in the night the learned curve goes where the one of the original goes") {
    // What a cold morning leaves in the trim must not be taken for a curve that is too low.
    constexpr int kDays = 50;
    Habit habit{"21/19", kMildNightC};
    SUBCASE("from 55") {
        habit.flow_at_design_c = 55.0F;
    }
    SUBCASE("from 80") {
        habit.flow_at_design_c = 80.0F;
    }
    const float original = live(kHybridOriginal, kWeathers[0], kDays, habit).back().design_flow_c;
    const float fixed = live(Deviations{}, kWeathers[0], kDays, habit).back().design_flow_c;
    CHECK(std::fabs(fixed - original) <= 5.0F);
    CHECK(fixed <= 70.0F);
}

TEST_CASE("B72: a curve that is too high goes down as in the original") {
    // The room is too warm without a setback. Only the falling trim tells the nightly step that the curve is too high.
    int days = 60;
    Weather weather{"8 degC outside, large radiators", 8.0F, 25.0F, 9'000.0F};
    Habit habit{"21/19", kMildNightC, 80.0F, true, false};
    float largest_difference_k = 10.0F;
    SUBCASE("mild weather") {}
    SUBCASE("a light house with sun") {
        weather = {"12 degC outside, sun", 12.0F, 12.0F, 6'500.0F, 2'500.0F};
        habit = {"21/18", 18.0F, 40.0F, true, false};
        days = 100;
        largest_difference_k = 5.0F;
    }
    const float original = live(kHybridOriginal, weather, days, habit).back().design_flow_c;
    const float fixed = live(Deviations{}, weather, days, habit).back().design_flow_c;
    CHECK(std::fabs(fixed - original) <= largest_difference_k);
}

TEST_CASE("B139: a curve that is far too low does not leave the room cold") {
    // The house needs 58. With 35 the boiler only pulses, and the nightly step does not learn from that.
    constexpr int kDays = 5;
    const std::vector<Day> days = live(Deviations{}, kWeathers[0], kDays, {"always 21", kDayC, 35.0F});
    for (const float too_cold_k : days.back().too_cold_by_k) {
        CHECK(too_cold_k <= 1.5F);
    }
}

TEST_CASE("without B139 the other fixes let the learned curve climb to its limit") {
    const std::vector<Day> days = live(without(&Deviations::reach_assist_is_temporary), kWeathers[1], 3);
    CHECK(days.back().design_flow_c == 85.0F);
}

/// One line of a table. The first day is left out: it starts at noon.
void print_line(const std::string& name, const std::vector<Day>& days) {
    float starts = 0.0F;
    float burner_s = 0.0F;
    float warmest = 0.0F;
    float highest = 0.0F;
    for (std::size_t i = 1; i < days.size(); ++i) {
        starts += static_cast<float>(days[i].starts);
        burner_s += static_cast<float>(days[i].burner_s);
        warmest = std::max(warmest, days[i].warmest_c);
        highest = std::max(highest, days[i].highest_flow_c);
    }
    const auto number = static_cast<float>(days.size() - 1);
    const auto errors = [](const Day& day) {
        for (const float error : day.too_cold_by_k) {
            std::cout << ' ' << error;
        }
        std::cout << " |";
    };
    std::cout << "| " << name << " | " << std::fixed << std::setprecision(1) << starts / number << " | "
              << burner_s / number / static_cast<float>(kHourS) << " |";
    errors(days[1]);
    errors(days.back());
    std::cout << ' ' << warmest << " | " << highest << " |";
    for (std::size_t i = 1; i < days.size(); ++i) {
        std::cout << ' ' << std::setprecision(0) << days[i].design_flow_c;
    }
    std::cout << " |\n";
}

TEST_CASE("night setback over weeks: a table for people, no check") {
    const char* const text = std::getenv("OT3_HOUSE_DAYS");
    if (text == nullptr) {
        return;
    }
    Deviations without_all_three = without(&Deviations::reach_assist_is_temporary);
    without_all_three.trim_waits_without_request = false;
    without_all_three.rise_keeps_trim = false;
    const std::array<Variant, 6> variants = {{
        {"original", kHybridOriginal},
        {"all fixes", Deviations{}},
        {"all without B72", without(&Deviations::trim_waits_without_request)},
        {"all without B73", without(&Deviations::rise_keeps_trim)},
        {"all without B139", without(&Deviations::reach_assist_is_temporary)},
        {"all without these three", without_all_three},
    }};
    const std::array<Habit, 4> habits = {{
        {},
        {"21/19", kMildNightC},
        {"always 21", kDayC},
        {"21/17, curve learning off", kNightC, 55.0F, false},
    }};
    for (const Habit& habit : habits) {
        for (const Weather& weather : kWeathers) {
            std::cout << "\n**" << weather.name << ", " << habit.name << "**\n\n"
                      << "| | Starts/day | Burner h/day | Too cold by K at 7, 9, 12, day 2 | the same, last day | "
                         "Warmest | Highest setpoint | Learned design flow from day 2 on |\n|---|---|---|---|---|---|"
                         "---|---|\n";
            for (const Variant& used : variants) {
                const int days = std::max(std::atoi(text), 2);
                print_line(used.name, live(used.deviations, weather, days, habit));
            }
        }
    }
}

}  // namespace
}  // namespace ot3::test
