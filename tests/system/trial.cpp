#include "trial.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <sstream>
#include <string_view>

#include "calendar.h"
#include "campaign.h"
#include "noise.h"

namespace ot3::sim {

namespace {

constexpr int kTickMs = 250;
constexpr double kWinterDays = 100.0;
constexpr double kHoursPerDay = 24.0;

struct Figure {
    std::string_view name;
    double (*value)(const Summary& summary);
};

double per_day(double value, const Summary& summary) {
    return value * kHoursPerDay / summary.hours;
}

constexpr std::array<Figure, 9> kFigures{{
    {"burner starts per day", [](const Summary& s) { return per_day(s.burns, s); }},
    {"short burns per day (< 8 min)", [](const Summary& s) { return per_day(s.short_burns, s); }},
    {"burner hours per day", [](const Summary& s) { return per_day(s.burn_hours, s); }},
    {"gas, kWh per day", [](const Summary& s) { return per_day(s.gas_kwh, s); }},
    {"room: mean distance from target, K", [](const Summary& s) { return s.mean_error_k(); }},
    {"room: too cold, K x h per day", [](const Summary& s) { return per_day(s.too_cold_kh, s); }},
    {"room: too warm, K x h per day", [](const Summary& s) { return per_day(s.too_warm_kh, s); }},
    {"mean flow setpoint while heating, C", [](const Summary& s) { return s.mean_flow_c(); }},
    {"hours per day with heat request", [](const Summary& s) { return per_day(s.heating_hours, s); }},
}};

struct Statistics {
    double mean = 0.0;
    double error = 0.0;  ///< of the mean
};

Statistics statistics(const std::vector<double>& values) {
    const auto count = static_cast<double>(values.size());
    double sum = 0.0;
    for (const double value : values) {
        sum += value;
    }
    const double mean = sum / count;
    double squares = 0.0;
    for (const double value : values) {
        squares += (value - mean) * (value - mean);
    }
    return {.mean = mean, .error = count > 1.0 ? std::sqrt(squares / (count - 1.0) / count) : 0.0};
}

}  // namespace

Scenario house_of(const Trial& trial, const Variant& variant, int number) {
    Scenario scenario;
    scenario.seed = static_cast<std::uint64_t>(number) + 1;
    scenario.duration_ms = trial.days * kDayMs;
    const auto first_day = static_cast<std::int64_t>(kWinterDays * random_unit(scenario.seed, Stream::Generator, 0));
    scenario.start_unix_s = utc_midnight(2026, 11, 20) + first_day * kDayMs / kSecondMs;
    scenario.at(0, Knob::TickMs, kTickMs).at(0, Knob::RoomStartC, 21);
    // As in compare_all(): between two clocks the original would show a fault that it does not have. An answer that is
    // newer than the pass would count as 49.7 days old, and heating would go off for a second, hundreds of times a day.
    scenario.at(0, Knob::OneClock, 1.0);
    for (const std::vector<Event>* changes : {&trial.common, &variant.changes}) {
        for (const Event& change : *changes) {
            scenario.at(change.at_ms, change.knob, change.value);
        }
    }
    return scenario;
}

TrialSide run_side(const Trial& trial, const Variant& variant) {
    std::vector<RunResult> results(static_cast<std::size_t>(trial.households));
    in_parallel(trial.households, trial.jobs, [&results, &trial, &variant](int i) {
        results[static_cast<std::size_t>(i)] = run(house_of(trial, variant, trial.first + i), variant.make);
    });
    TrialSide side{.name = variant.name, .households = {}, .violations = {}};
    for (const RunResult& result : results) {
        side.households.push_back(result.summary);
        side.violations.insert(side.violations.end(), result.violations.begin(), result.violations.end());
    }
    return side;
}

std::string table_of(const TrialSide& a, const TrialSide& b) {
    constexpr int kNameWidth = 38;
    constexpr int kWidth = 12;
    std::ostringstream text;
    text << std::left << std::setw(kNameWidth) << "" << std::right << std::setw(kWidth) << a.name << std::setw(kWidth)
         << b.name << std::setw(kWidth) << "difference" << "   standard error\n"
         << std::fixed << std::setprecision(2);
    for (const Figure& figure : kFigures) {
        std::vector<double> first;
        std::vector<double> second;
        std::vector<double> difference;
        for (std::size_t i = 0; i < a.households.size(); ++i) {
            first.push_back(figure.value(a.households[i]));
            second.push_back(figure.value(b.households[i]));
            difference.push_back(second.back() - first.back());
        }
        const Statistics change = statistics(difference);
        text << std::left << std::setw(kNameWidth) << figure.name << std::right << std::setw(kWidth)
             << statistics(first).mean << std::setw(kWidth) << statistics(second).mean << std::showpos
             << std::setw(kWidth) << change.mean << std::noshowpos << "   +/- " << change.error << "\n";
    }
    for (const TrialSide* side : {&a, &b}) {
        if (!side->violations.empty()) {
            text << "broken rules, " << side->name << ":\n" << text_of(side->violations);
        }
    }
    return text.str();
}

}  // namespace ot3::sim
