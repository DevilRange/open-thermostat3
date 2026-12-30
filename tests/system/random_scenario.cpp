#include "random_scenario.h"

#include <array>
#include <cmath>
#include <initializer_list>
#include <iterator>

#include "boiler.h"
#include "calendar.h"
#include "noise.h"

namespace ot3::sim {

namespace {

class Dice {
public:
    explicit Dice(std::uint64_t seed) : seed_(seed) {}

    double between(double lowest, double highest) {
        return lowest + (highest - lowest) * random_unit(seed_, Stream::Generator, ++throws_);
    }
    /// Lowest and highest included, in whole steps.
    double stepped(double lowest, double highest, double step) {
        const double steps = std::round((highest - lowest) / step) + 1.0;
        return lowest + step * std::floor(between(0.0, steps));
    }
    bool chance(double probability) { return between(0.0, 1.0) < probability; }
    double one_of(std::initializer_list<double> values) {
        const auto index = static_cast<std::ptrdiff_t>(between(0.0, static_cast<double>(values.size())));
        return *std::next(values.begin(), index);
    }
    /// Short times as often as long ones: from 10 s to 6 h.
    std::int64_t while_ms() {
        constexpr double kShortestS = 10.0;
        constexpr double kLongestS = 21600.0;
        const double seconds = kShortestS * std::exp(between(0.0, std::log(kLongestS / kShortestS)));
        return std::llround(seconds) * kSecondMs;
    }

private:
    std::uint64_t seed_;
    std::int64_t throws_ = 0;
};

std::int64_t start_day(Dice& dice) {
    switch (static_cast<int>(dice.between(0.0, 5.0))) {
        case 0:
            return utc_midnight(2027, 3, 27);  // the night after: summer time begins
        case 1:
            return utc_midnight(2027, 10, 30);  // the night after: it ends
        case 2:
            return utc_midnight(2027, 5, 12);  // the day of the year no longer fits into 7 bits (B08)
        default:
            return utc_midnight(2026, 11, 1) +
                   static_cast<std::int64_t>(dice.stepped(0.0, 120.0, 1.0)) * kDayMs / kSecondMs;
    }
}

void choose_house(Dice& dice, Scenario& scenario) {
    scenario.at(0, Knob::OutsideMeanC, dice.stepped(-8.0, 14.0, 1.0));
    scenario.at(0, Knob::OutsideSwingK, dice.stepped(1.0, 8.0, 1.0));
    scenario.at(0, Knob::LossWPerK, dice.stepped(90.0, 220.0, 10.0));
    scenario.at(0, Knob::RoomStartC, dice.stepped(12.0, 24.0, 0.5));
    scenario.at(0, Knob::BoilerMaxC, dice.one_of({80, 80, 70, 60}));
    scenario.at(0, Knob::BoilerUpperC, dice.one_of({80, 80, 75, 85}));
    scenario.at(0, Knob::BoilerSimple, dice.chance(0.15) ? 1 : 0);
    scenario.at(0, Knob::BoilerOutside, dice.one_of({0, 0, 0, 1, 2, 3}));
    scenario.at(0, Knob::BoilerTank, dice.chance(0.3) ? 1 : 0);
    scenario.at(0, Knob::BoilerForgets, dice.chance(0.5) ? 1 : 0);
    choose_boiler(scenario, kBoilerTypes.at(static_cast<std::size_t>(dice.one_of({0, 0, 1, 2}))));
    scenario.at(0, Knob::AnswerMs, dice.one_of({50, 100, 200, 240, 700, 900}));
    scenario.at(0, Knob::PushPeriodS, dice.one_of({10, 60, 60, 300, 900}));
    scenario.at(0, Knob::PushLossPercent, dice.one_of({0, 0, 5, 30}));
}

void choose_settings(Dice& dice, Scenario& scenario) {
    scenario.at(0, Knob::Mode, dice.one_of({1, 1, 1, 1, 0, 2, 3}));
    scenario.at(0, Knob::Algorithm, dice.one_of({0, 0, 1, 2, 3}));
    scenario.at(0, Knob::TargetC, dice.stepped(17.0, 23.0, 0.5));
    scenario.at(0, Knob::Kp, dice.one_of({30, 45, 15}));
    scenario.at(0, Knob::Ki, dice.one_of({0.01, 0.005, 0.02}));
    scenario.at(0, Knob::ChMinC, dice.one_of({0, 0, 35, 40, 45}));
    scenario.at(0, Knob::ChMaxC, dice.one_of({0, 0, 10, 40, 55, 65}));
    scenario.at(0, Knob::ManualC, dice.one_of({50, 40, 0, 85}));
    scenario.at(0, Knob::HeatOnFailure, dice.chance(0.5) ? 1 : 0);
    scenario.at(0, Knob::RoomSource, dice.stepped(0.0, 3.0, 1.0));
    scenario.at(0, Knob::OutsideSource, dice.stepped(0.0, 6.0, 1.0));
    scenario.at(0, Knob::ScheduleProgram, dice.one_of({0, 1, 2}));
    scenario.at(0, Knob::FailureC, dice.one_of({45, 45, 30, 60, 5}));
    scenario.at(0, Knob::RoomFilter, dice.one_of({0.00833, 0.00833, 0.02, 0.1, 1}));
    scenario.at(0, Knob::BandTopK, dice.one_of({0.15, 0.15, 0.5, 0}));
    scenario.at(0, Knob::BandBottomK, dice.one_of({-0.15, -0.15, -0.5, 0}));
    scenario.at(0, Knob::CurveOffsetC, dice.one_of({54, 54, 40, 70}));
    scenario.at(0, Knob::CurveSlope, dice.one_of({-1.2, -1.2, -0.5, -2.5}));
    scenario.at(0, Knob::HotWater, dice.chance(0.8) ? 1 : 0);
    scenario.at(0, Knob::HotWaterC, dice.one_of({60, 50, 45, 65}));
    scenario.at(0, Knob::PidFloorC, dice.one_of({0, 0, 35, 37, 45, 60}));
    if (dice.chance(0.4)) {  // on the day of the start or the next one, so that one-day runs meet it
        const auto weekday = central_european_time(scenario.start_unix_s).weekday;
        scenario.at(0, Knob::Legionella, 1);
        scenario.at(0, Knob::LegionellaWeekday, static_cast<int>(weekday + dice.stepped(0.0, 1.0, 1.0)) % 7);
    }
}

/// A knob goes to `value` and back to where it was at the start.
void for_a_while(Dice& dice, Scenario& scenario, std::int64_t at_ms, Knob knob, double value) {
    double before = info(knob).start;
    for (const Event& event : scenario.events) {
        if (event.at_ms == 0 && event.knob == knob) {
            before = event.value;
        }
    }
    scenario.at(at_ms, knob, value);
    scenario.at(at_ms + dice.while_ms(), knob, before);
}

void disturb_technology(Dice& dice, Scenario& scenario, std::int64_t at_ms) {
    constexpr std::array<Knob, 6> kSensors{Knob::BuiltinFault, Knob::ExternalFault,    Knob::PushedFault,
                                           Knob::BleFault,     Knob::OutsidePushFault, Knob::WeatherFault};
    switch (static_cast<int>(dice.between(0.0, 10.0))) {
        case 0:
        case 1:
        case 2: {  // the same fault for all sensors, so that the chosen one is among them
            const double fault = dice.stepped(1.0, 5.0, 1.0);
            const std::int64_t end_ms = at_ms + dice.while_ms();
            for (const Knob sensor : kSensors) {
                scenario.at(at_ms, sensor, fault);
                scenario.at(end_ms, sensor, 0);
            }
            break;
        }
        case 3:
            for_a_while(dice, scenario, at_ms, Knob::Line, dice.stepped(1.0, 3.0, 1.0));
            break;
        case 4:
            for_a_while(dice, scenario, at_ms, Knob::Stm32Silent, 1);
            break;
        case 5:
            for_a_while(dice, scenario, at_ms, Knob::BoilerOutside, dice.stepped(0.0, 3.0, 1.0));
            break;
        case 6:
            for_a_while(dice, scenario, at_ms, Knob::Network, 0);
            break;
        case 7:
            scenario.at(at_ms, Knob::RestartS, dice.one_of({0, 0, 5, 60}));
            break;
        case 8:
            scenario.at(at_ms, Knob::PowerCutS, dice.one_of({1, 30, 600, 7200}));
            break;
        default:
            for_a_while(dice, scenario, at_ms, Knob::BoilerFault, 1);
            break;
    }
}

void disturb_by_people(Dice& dice, Scenario& scenario, std::int64_t at_ms) {
    switch (static_cast<int>(dice.between(0.0, 14.0))) {
        case 0:
        case 1:
            scenario.at(at_ms, Knob::TargetC, dice.stepped(16.0, 24.0, 0.5));
            break;
        case 2:
        case 3:
            for_a_while(dice, scenario, at_ms, Knob::Mode, dice.stepped(0.0, 3.0, 1.0));
            break;
        case 4:
            scenario.at(at_ms, Knob::Algorithm, dice.stepped(0.0, 3.0, 1.0));
            break;
        case 5:
            for_a_while(dice, scenario, at_ms, Knob::RoomSource, dice.stepped(0.0, 3.0, 1.0));
            break;
        case 6:
            for_a_while(dice, scenario, at_ms, Knob::OutsideSource, dice.stepped(0.0, 6.0, 1.0));
            break;
        case 7:
            scenario.at(at_ms, Knob::ChMaxC, dice.one_of({0, 10, 45, 60}));
            break;
        case 8: {
            const Knob knob = dice.chance(0.5) ? Knob::ChMinC : Knob::PidFloorC;
            scenario.at(at_ms, knob, dice.one_of({0, 30, 40, 50}));
            break;
        }
        case 9:
            for_a_while(dice, scenario, at_ms, Knob::Window, 1);
            break;
        case 10:
            for_a_while(dice, scenario, at_ms, Knob::HotWater, dice.stepped(0.0, 1.0, 1.0));
            break;
        case 11:
            scenario.at(at_ms, Knob::HotWaterC, dice.one_of({45, 55, 60, 65}));
            break;
        case 12:
            scenario.at(at_ms, Knob::HoldC, dice.stepped(14.0, 24.0, 0.5));
            scenario.at(at_ms, Knob::HoldMinutes, dice.one_of({20, 60, 300}));
            break;
        default:
            for_a_while(dice, scenario, at_ms, Knob::ClockErrorS, dice.one_of({-7200, 3600, 86400, -86400}));
            break;
    }
}

/// Two rare cases that would hardly ever come up by themselves: a hot-water setpoint outside of the boiler's range
/// (B146), and no boiler in the hour of the weekly boost (B147).
void rare_hot_water_cases(Dice& dice, Scenario& scenario) {
    struct Range {
        int lowest_c;
        int highest_c;
    };
    constexpr std::array<Range, 6> kRanges{{{35, 65}, {35, 65}, {35, 55}, {50, 60}, {0, 0}, {255, 255}}};
    const Range& range = kRanges.at(static_cast<std::size_t>(dice.one_of({0, 1, 2, 3, 4, 5})));
    scenario.at(0, Knob::BoilerHotLowestC, range.lowest_c);
    scenario.at(0, Knob::BoilerHotHighestC, range.highest_c);

    const bool is_away = dice.chance(0.3);
    const std::int64_t early_ms = static_cast<std::int64_t>(dice.stepped(0.0, 60.0, 1.0)) * kMinuteMs;
    const auto weekday = std::ranges::find_if(
        scenario.events, [](const Event& event) { return event.at_ms == 0 && event.knob == Knob::LegionellaWeekday; });
    if (!is_away || weekday == scenario.events.end()) {
        return;
    }
    const auto day = static_cast<int>(weekday->value);
    for (std::int64_t at_ms = kHourMs; at_ms < scenario.duration_ms; at_ms += kMinuteMs) {
        constexpr int kHourOfBoost = 2;
        const WallClock clock = central_european_time(scenario.start_unix_s + at_ms / kSecondMs);
        if (clock.weekday == day && clock.hour == kHourOfBoost) {
            for_a_while(dice, scenario, std::max(at_ms - early_ms, kMinuteMs), Knob::Line, 1);
            return;
        }
    }
}

}  // namespace

Scenario random_scenario(std::uint64_t seed, const RandomPlan& plan) {
    Dice dice{seed};
    Scenario scenario;
    scenario.seed = seed;
    scenario.duration_ms = plan.duration_ms;
    scenario.start_unix_s = start_day(dice);
    scenario.start_unix_s += static_cast<std::int64_t>(dice.between(0.0, 86400.0));
    const auto duration = static_cast<double>(plan.duration_ms);
    if (dice.chance(0.4)) {
        scenario.counter_start_ms = 0U - static_cast<std::uint32_t>(dice.between(1.0, duration));
    }
    scenario.at(0, Knob::TickMs, plan.tick_ms);
    choose_house(dice, scenario);
    choose_settings(dice, scenario);

    const double days = duration / static_cast<double>(kDayMs);
    const int count = static_cast<int>(std::lround(days * plan.disturbances_per_day));
    for (int i = 0; i < count; ++i) {
        const std::int64_t at_ms = std::llround(dice.between(1.0, duration) / 1000.0) * kSecondMs;
        if (dice.chance(0.5)) {
            disturb_technology(dice, scenario, at_ms);
        } else {
            disturb_by_people(dice, scenario, at_ms);
        }
    }
    const int showers = static_cast<int>(std::lround(days * dice.between(1.0, 6.0)));
    for (int i = 0; i < showers; ++i) {
        const std::int64_t at_ms = std::llround(dice.between(1.0, duration) / 1000.0) * kSecondMs;
        scenario.at(at_ms, Knob::TapMinutes, dice.stepped(1.0, 12.0, 1.0));
    }
    rare_hot_water_cases(dice, scenario);
    return scenario;
}

}  // namespace ot3::sim
