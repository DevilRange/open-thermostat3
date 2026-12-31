#include "lost_values.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "controllers.h"
#include "trial.h"

namespace ot3::sim {

namespace {

constexpr double kHoursPerDay = 24.0;
constexpr double kCaseWarmerK = 1.5;  // users report 0.8 to 2 K
constexpr int kBle = 2;
constexpr int kBoilerSource = 6;

struct Loss {
    double from_h = 0.0;  // since the begin of the 6 days in which all of them come once
    double hours = 0.0;
    Knob knob = Knob::BleFault;
    double fault = 0.0;
};
constexpr double kSilent = 1.0;
constexpr double kFlaps = 5.0;
constexpr double kInvalid = 2.0;  // the boiler answers DATA-INVALID
constexpr double kRoundDays = 6.0;

/// Short and long ones, by day and by night, both at the same time, and a radio that comes and goes.
constexpr std::array<Loss, 12> kLosses{{
    {4.0, 0.03, Knob::BleFault, kSilent},  // shorter than the limit of 3 minutes
    {6.5, 0.2, Knob::BleFault, kSilent},   // just as the house warms up
    {15.0, 9.0, Knob::BleFault, kSilent},
    {30.0, 26.0, Knob::BleFault, kSilent},  // an empty battery
    {60.0, 6.0, Knob::BleFault, kFlaps},
    {76.0, 0.5, Knob::BoilerOutside, kInvalid},
    {80.0, 9.0, Knob::BoilerOutside, kInvalid},  // longer than the last value counts
    {82.0, 3.0, Knob::BleFault, kSilent},
    {100.0, 1.0, Knob::BoilerOutside, kInvalid},
    {101.5, 2.0, Knob::BleFault, kSilent},
    {110.0, 14.0, Knob::BoilerOutside, kInvalid},
    {112.0, 10.0, Knob::BleFault, kSilent},
}};

std::int64_t ms_of(double hours) {
    return std::llround(hours * static_cast<double>(kHourMs));
}

/// What the simulation tells, tick by tick.
class Watch {
public:
    void add(const Truth& truth, const ThermostatState& state) {
        const double hours = static_cast<double>(truth.tick_ms) / static_cast<double>(kHourMs);
        if (truth.settings.room_setpoint_c != target_c_) {
            target_c_ = truth.settings.room_setpoint_c;
            target_ms_ = truth.now_ms;
        }
        constexpr std::int64_t kSettledMs = 15 * kMinuteMs;
        constexpr double kFarOffK = 0.5;
        const bool is_settled = truth.now_ms - target_ms_ > kSettledMs;
        const double above_k = truth.air_c - static_cast<double>(target_c_);
        const bool is_needless = is_settled && state.heating && above_k > kFarOffK;
        const bool is_missing = is_settled && !state.heating && above_k < -kFarOffK;
        needless_ms_ = is_needless ? needless_ms_ + truth.tick_ms : 0;
        result_.needless_ms = std::max(result_.needless_ms, needless_ms_);
        result_.needless_hours += is_needless ? hours : 0.0;
        result_.missing_hours += is_missing ? hours : 0.0;
        if (truth.now_ms > kDayMs) {
            result_.lowest_air_c = is_begun_ ? std::min(result_.lowest_air_c, truth.air_c) : truth.air_c;
            result_.highest_air_c = is_begun_ ? std::max(result_.highest_air_c, truth.air_c) : truth.air_c;
            is_begun_ = true;
        }
        if (state.on_builtin != on_builtin_) {
            on_builtin_ = state.on_builtin;
            result_.takeovers += on_builtin_ ? 1 : 0;
            if (!on_builtin_) {
                result_.shortest_stand_in_ms = std::min(result_.shortest_stand_in_ms, truth.now_ms - changed_ms_);
            }
            changed_ms_ = truth.now_ms;
        }
        result_.stand_in_hours += on_builtin_ ? hours : 0.0;
    }
    [[nodiscard]] LostValuesResult result(const Summary& summary) {
        result_.summary = summary;
        return result_;
    }

private:
    LostValuesResult result_;
    float target_c_ = 0.0F;
    std::int64_t target_ms_ = 0;
    std::int64_t needless_ms_ = 0;
    std::int64_t changed_ms_ = 0;
    bool on_builtin_ = false;
    bool is_begun_ = false;
};

}  // namespace

Scenario scenario_of(const LostValues& run) {
    Scenario scenario = house_of({.common = {}, .days = run.days}, {}, run.house);
    scenario.at(0, Knob::Algorithm, static_cast<double>(run.algorithm))
        .at(0, Knob::ScheduleProgram, 1)
        .at(0, Knob::OutsideMeanC, run.outside_c)
        .at(0, Knob::TapMinutes, run.tap_minutes)
        .at(0, Knob::BurnerProtection, run.burner_protection)
        .at(0, Knob::RoomSource, kBle)
        .at(0, Knob::OutsideSource, kBoilerSource)
        .at(0, Knob::SensorFallback, run.fallback ? 1 : 0)
        .at(0, Knob::BuiltinWarmerK, kCaseWarmerK);
    const double all_hours = run.days * kHoursPerDay;
    for (double begin_h = 0.0; run.loses && begin_h < all_hours; begin_h += kRoundDays * kHoursPerDay) {
        for (const Loss& loss : kLosses) {
            const double from_h = begin_h + loss.from_h;
            scenario.at(ms_of(from_h), loss.knob, loss.fault).at(ms_of(from_h + loss.hours), loss.knob, 0);
        }
    }
    return scenario;
}

MakeThermostat controller_of(const LostValues& run) {
    return *controller_by_name(run.bridge ? "core" : "core-lost_boiler_value_bridged");
}

LostValuesResult run(const LostValues& wanted) {
    Simulation simulation(scenario_of(wanted), controller_of(wanted));
    Watch watch;
    while (!simulation.finished()) {
        simulation.tick();
        watch.add(simulation.truth(), simulation.state());
    }
    return watch.result(simulation.recorder().summary());
}

LastHour run(const OutOfReach& wanted) {
    constexpr double kRoomC = 21.0;               // also the target
    constexpr std::int64_t kLostFromMs = kDayMs;  // the difference of the sensors is learned before
    constexpr std::int64_t kLostToMs = 2 * kDayMs;
    Scenario scenario = house_of({.common = {}, .days = 2}, {}, 0);
    scenario.at(0, Knob::Algorithm, static_cast<double>(wanted.algorithm))
        .at(0, Knob::TargetC, kRoomC)
        .at(0, Knob::RoomSource, kBle)
        .at(0, Knob::SensorFallback, wanted.fallback ? 1 : 0)
        .at(0, Knob::BuiltinWarmerK, wanted.builtin_c - kRoomC)
        .at(0, Knob::BuiltinFault, static_cast<double>(SensorFault::Frozen))  // stays at its first value
        .at(kLostFromMs, Knob::BleFault, static_cast<double>(SensorFault::Silent));
    Simulation simulation(scenario, *controller_by_name("core"));
    LastHour result;
    while (!simulation.finished()) {
        simulation.tick();
        const Truth& truth = simulation.truth();
        if (truth.now_ms < kLostToMs - kHourMs) {
            continue;
        }
        result.highest_air_c = std::max(result.highest_air_c, truth.air_c);
        result.heating_hours +=
            simulation.state().heating ? static_cast<double>(truth.tick_ms) / static_cast<double>(kHourMs) : 0.0;
    }
    return result;
}

std::string heading_of_lost_values() {
    return "algorithm protection tap outside house losses fallback bridge | starts/d short/d gas_kWh/d cold_Kh/d "
           "warm_Kh/d "
           "lowest highest | needless_min needless_h takeovers shortest_min stand_in_h missing_h\n";
}

std::string line_of(const LostValues& wanted, const LostValuesResult& result) {
    const Summary& summary = result.summary;
    const auto per_day = [&summary](double value) { return value * kHoursPerDay / summary.hours; };
    const auto minutes = [](std::int64_t ms) { return static_cast<double>(ms) / static_cast<double>(kMinuteMs); };
    std::ostringstream text;
    text << std::fixed << std::setprecision(1) << static_cast<int>(wanted.algorithm) << " "
         << static_cast<int>(wanted.burner_protection) << " " << wanted.tap_minutes << " " << wanted.outside_c << " "
         << wanted.house << " " << wanted.loses << " " << wanted.fallback << " " << wanted.bridge << " | "
         << per_day(summary.burns) << " " << per_day(summary.short_burns) << " " << per_day(summary.gas_kwh) << " "
         << std::setprecision(2) << per_day(summary.too_cold_kh) << " " << per_day(summary.too_warm_kh) << " "
         << result.lowest_air_c << " " << result.highest_air_c << " | " << std::setprecision(1)
         << minutes(result.needless_ms) << " " << result.needless_hours << " " << result.takeovers << " "
         << (result.shortest_stand_in_ms == kForeverMs ? 0.0 : minutes(result.shortest_stand_in_ms)) << " "
         << result.stand_in_hours << " " << result.missing_hours << "\n";
    return text.str();
}

}  // namespace ot3::sim
