// The long part of the system simulation, started by hand. Without arguments it prints how to use it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "campaign.h"
#include "closer_look.h"
#include "controllers.h"
#include "fix_campaign.h"
#include "known_faults.h"
#include "parse.h"
#include "random_scenario.h"
#include "reducer.h"
#include "situations.h"
#include "trial.h"

namespace {

using namespace ot3::sim;

constexpr std::string_view kUsage = R"(system_long COMMAND [OPTIONS]
  random        random days with random disturbances
  situations    the fixed list, with every algorithm, and a sweep over 200 phases of the counter wrap
  uptime        60 days without a restart, past the middle and the wrap of the counter, in coarse steps
  replay FILE   one kept scenario, with the last minutes before the first broken rule
  compare       two variants in the same houses and the same weather, all tasks with one clock (--set one_clock 0: two)
  houses        the houses of compare with one controller: one line of figures for each, to compare many controllers.
  trace         one of these houses, --seed its number from 1: a line every --runs seconds (10), seconds --from to --to
  fixes         the original against the core with fixes switched on: side effects, equal again, newly broken rules.
                Without --fix: one group of switches after the other
  all-but-one   the same with all fixes but one group against all fixes
  pairs         the same with every pair of groups
  blame         because of which fault the original breaks which rule, and whether that is on the list
  controllers   names for --controller, also of all but some or only some fixes
Options
  --controller NAME   default: core
  --runs N            random: number of runs (100). fixes, all-but-one, pairs, blame: random days in place of the fixed situations
  --days N            random, compare: length of a run (1; compare 14)
  --seed N            random: first seed (1); compare, houses: number of the first house
  --households N      compare: number of houses (8)
  --jobs N            threads (4)
  --out DIR           random, situations: folder for the reduced scenarios of failing runs
  --set KNOB VALUE    compare, random, situations, uptime: in every run, may be repeated; burner_protection 2 = F05 Balanced
  --a, --b KNOB VALUE compare: only for variant A or only for B
  --controller-b NAME compare: another controller for variant B
  --fix NAME          fixes, all-but-one: only this switch, by its name or B number; may be repeated, then all of them together
  --uptime 1          fixes, blame: runs of 60 days, the fixed ones and with --runs random ones
  --from N, --to N    fixes, all-but-one, pairs: only these combinations, counted from 1, to split a long campaign
Exit code: 0 no rule broken, or only by faults of the original that are on the list; 1 a rule broken; 2 wrong use
)";

struct Options {
    std::string controller = "core";
    std::string controller_b;
    std::string file;
    std::string out;
    int runs = 0;
    int days = 0;
    int seed = 1;
    int households = 8;
    int jobs = 4;
    int from = 1;
    int to = 100'000;
    std::vector<std::string> fixes;
    std::vector<Event> common;
    std::vector<Event> changes_a;
    std::vector<Event> changes_b;
    bool uptime = false;
    bool valid = true;
};

int wrong_use(std::string_view reason) {
    std::cerr << reason << "\n\n" << kUsage;
    return 2;
}

bool take_number(std::string_view name, std::string_view value, Options& options) {
    struct Entry {
        std::string_view name;
        int* number;
    };
    for (const Entry& entry :
         {Entry{"--runs", &options.runs}, Entry{"--days", &options.days}, Entry{"--seed", &options.seed},
          Entry{"--households", &options.households}, Entry{"--jobs", &options.jobs}, Entry{"--from", &options.from},
          Entry{"--to", &options.to}}) {
        if (entry.name == name) {
            return parse(value, *entry.number) && *entry.number > 0;
        }
    }
    return false;
}

bool take_text(std::string_view name, std::string_view value, Options& options) {
    if (name == "--controller") {
        options.controller = value;
    } else if (name == "--controller-b") {
        options.controller_b = value;
    } else if (name == "--out") {
        options.out = value;
    } else if (name == "--uptime") {
        options.uptime = value == "1";
    } else if (name == "--fix") {
        options.fixes.emplace_back(value);
    } else {
        return take_number(name, value, options);
    }
    return true;
}

bool take_knob(std::string_view name, std::string_view knob_name, std::string_view value, Options& options) {
    const std::optional<Knob> knob = knob_by_name(knob_name);
    double number = 0.0;
    if (!knob || !parse(value, number) || !(number >= info(*knob).lowest && number <= info(*knob).highest)) {
        return false;
    }
    std::vector<Event>& target =
        name == "--set" ? options.common : (name == "--a" ? options.changes_a : options.changes_b);
    target.push_back({.at_ms = 0, .knob = *knob, .value = number});
    return true;
}

Options read_options(std::span<const std::string_view> arguments) {
    Options options;
    std::size_t i = 0;
    while (i < arguments.size() && options.valid) {
        const std::string_view name = arguments[i];
        const std::size_t left = arguments.size() - i - 1;
        if ((name == "--set" || name == "--a" || name == "--b") && left >= 2) {
            options.valid = take_knob(name, arguments[i + 1], arguments[i + 2], options);
            i += 3;
        } else if (name.starts_with("--") && left >= 1) {
            options.valid = take_text(name, arguments[i + 1], options);
            i += 2;
        } else {
            options.valid = !name.starts_with("--") && options.file.empty();
            options.file = name;
            ++i;
        }
    }
    return options;
}

/// Prints the failures and keeps a reduced scenario of the first few in the folder of --out.
int report(const std::vector<Failure>& failures, const MakeThermostat& make, const Options& options) {
    constexpr std::size_t kMostReduced = 10;
    constexpr std::size_t kMostRuns = 500;
    std::cout << text_of(failures) << failures.size() << " runs with broken rules\n";
    if (options.out.empty() || failures.empty()) {
        return failures.empty() ? 0 : 1;
    }
    std::filesystem::create_directories(options.out);
    for (std::size_t i = 0; i < std::min(failures.size(), kMostReduced); ++i) {
        const Rule rule = failures[i].violations.front().rule;
        const ReducedScenario reduced = reduce(failures[i].situation.scenario, breaks_rule(make, rule), kMostRuns);
        const auto path = std::filesystem::path{options.out} / ("failure-" + std::to_string(i + 1) + ".txt");
        std::ofstream file{path};
        file << "# " << failures[i].situation.name << "\n# breaks: " << name_of(rule) << "\n"
             << to_text(reduced.scenario);
        std::cout << "kept as " << path.string() << " after " << reduced.runs << " runs\n";
    }
    return 1;
}

int run_random(const Options& options, const MakeThermostat& make) {
    RandomPlan plan;
    plan.duration_ms = std::max(1, options.days) * kDayMs;
    const auto nth = [&options, &plan](int i) {
        const auto seed = static_cast<std::uint64_t>(options.seed + i);
        const std::string name = "random run, seed " + std::to_string(seed);
        return with_events({{name, random_scenario(seed, plan)}}, options.common).front();
    };
    constexpr int kUsualRuns = 100;
    return report(check_all(options.runs > 0 ? options.runs : kUsualRuns, nth, make, options.jobs), make, options);
}

int run_situations(const Options& options, const MakeThermostat& make) {
    constexpr int kPhases = 200;
    std::vector<Situation> list = wrap_sweep(kPhases);
    for (const Algorithm algorithm : kAlgorithms) {
        for (Situation& situation : situations(algorithm)) {
            situation.name = "algorithm " + std::to_string(static_cast<int>(algorithm)) + ": " + situation.name;
            list.push_back(std::move(situation));
        }
    }
    std::cout << list.size() << " situations\n";
    return report(check_all(with_events(list, options.common), make, options.jobs), make, options);
}

/// 60 days without a restart: the counter passes the middle of its range after 24.9 days and wraps after 49.7.
std::vector<Situation> long_uptimes(const Options& options, int count) {
    constexpr int kDays = 60;
    std::vector<Situation> list;
    for (int seed = options.seed; seed < options.seed + count; ++seed) {
        RandomPlan plan;
        plan.duration_ms = kDays * kDayMs;
        plan.tick_ms = 1000;
        plan.disturbances_per_day = 3;
        Scenario scenario = random_scenario(static_cast<std::uint64_t>(seed), plan);
        std::erase_if(scenario.events,
                      [](const Event& event) { return event.knob == Knob::RestartS || event.knob == Knob::PowerCutS; });
        scenario.counter_start_ms = 0;
        list.push_back({"60 days, seed " + std::to_string(seed), scenario});
    }
    return with_events(list, options.common);
}

int run_uptime(const Options& options, const MakeThermostat& make) {
    const int count = options.runs > 0 ? options.runs : options.jobs;
    return report(check_all(long_uptimes(options, count), make, options.jobs), make, options);
}

int run_replay(const Options& options, const MakeThermostat& make) {
    std::ifstream file{options.file};
    const std::string text{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    const ScenarioOrError read = scenario_from_text(text);
    if (!file || !read.scenario) {
        return wrong_use("cannot read " + options.file + ": " + read.error);
    }
    const RunResult result = run(*read.scenario, make, true);
    std::cout << text_of(result.violations) << result.last_minutes << result.violations.size() << " rules broken\n";
    return result.violations.empty() ? 0 : 1;
}

Trial trial_of(const Options& options) {
    constexpr int kUsualDays = 14;
    return {.common = options.common,
            .days = options.days > 0 ? options.days : kUsualDays,
            .households = options.households,
            .first = options.seed - 1,
            .jobs = options.jobs};
}

int run_compare(const Options& options, const MakeThermostat& make) {
    const std::string& name_b = options.controller_b.empty() ? options.controller : options.controller_b;
    const std::optional<MakeThermostat> make_b = controller_by_name(name_b);
    if (!make_b) {
        return wrong_use("unknown controller: " + name_b);
    }
    const Trial trial = trial_of(options);
    const TrialSide a = run_side(trial, {.name = "A", .make = make, .changes = options.changes_a});
    const TrialSide b = run_side(trial, {.name = "B", .make = *make_b, .changes = options.changes_b});
    std::cout << table_of(a, b);
    return a.violations.empty() && b.violations.empty() ? 0 : 1;
}

std::vector<Situation> runs_for_fixes(const Options& options) {
    constexpr int kTickMs = 250;
    if (options.uptime) {
        std::vector<Situation> list = long_situations();
        std::ranges::move(long_uptimes(options, options.runs), std::back_inserter(list));
        return list;
    }
    std::vector<Situation> list;
    for (int i = 0; i < options.runs; ++i) {
        const auto seed = static_cast<std::uint64_t>(options.seed + i);
        const RandomPlan plan{.tick_ms = kTickMs};
        list.push_back({"random day, seed " + std::to_string(seed), random_scenario(seed, plan)});
    }
    if (options.runs == 0) {
        constexpr int kPhases = 5;
        list = wrap_sweep(kPhases);
        for (const Algorithm algorithm : kAlgorithms) {
            for (Situation& situation : situations(algorithm, kTickMs)) {
                situation.name = "algorithm " + std::to_string(static_cast<int>(algorithm)) + ": " + situation.name;
                list.push_back(std::move(situation));
            }
        }
    }
    return list;
}

enum class Campaign : std::uint8_t { Fixes, AllButOne, Pairs };

std::vector<std::vector<Switch>> combinations(const Options& options, Campaign campaign) {
    std::vector<std::vector<Switch>> chosen = campaign == Campaign::Pairs ? fix_pairs() : fix_groups();
    if (!options.fixes.empty()) {
        chosen = {switches_named(options.fixes)};
    }
    if (campaign == Campaign::AllButOne) {
        std::vector<Switch> together;
        for (const std::string& name : options.fixes) {
            const std::vector<Switch> one = switches_named({name});
            together = one.empty() ? one : joined(together, to_take_out(one));
        }
        const auto last = options.fixes.empty() ? chosen.end() - 1 : chosen.begin();  // all together
        std::transform(chosen.begin(), last, chosen.begin(), [](const auto& group) { return to_take_out(group); });
        chosen.front() = options.fixes.empty() ? chosen.front() : together;
    }
    return chosen;
}

int run_fixes(const Options& options, Campaign campaign) {
    const std::vector<std::vector<Switch>> chosen = combinations(options, campaign);
    if (chosen.front().empty()) {
        return wrong_use("unknown fix");
    }
    const bool pairs = campaign == Campaign::Pairs;
    const Against against = campaign == Campaign::AllButOne ? Against::AllFixes : Against::Original;
    const std::vector<Situation> list = runs_for_fixes(options);
    const std::vector<std::vector<bool>> met =
        pairs ? conditions_met(list, options.jobs) : std::vector<std::vector<bool>>{};
    Trials trials{list};
    std::map<Outcome, int> count;
    int excused_runs = 0;
    std::map<std::string, int> excused_by;
    for (std::size_t i = static_cast<std::size_t>(options.from) - 1;
         i < std::min(chosen.size(), static_cast<std::size_t>(options.to)); ++i) {
        const FixResult result =
            pairs ? try_fixes(chosen[i], runs_that_concern(chosen[i], list, met), options.jobs, against)
                  : trials.try_fixes(chosen[i], options.jobs, against);
        std::cout << i + 1 << "/" << chosen.size() << " " << text_of(result) << std::flush;
        ++count[result.outcome()];
        excused_runs += result.by_listed_faults;
        for (const auto& [bug, runs] : result.listed_faults) {
            excused_by[bug] += runs;
        }
    }
    std::cout << "in all:";
    for (const auto& [outcome, number] : count) {
        std::cout << " " << number << " " << label(outcome);
    }
    std::cout << "; broken rules excused by the list in " << excused_runs << " runs";
    for (const auto& [bug, runs] : excused_by) {
        std::cout << ", " << bug << " in " << runs;
    }
    std::cout << "\n";
    return count.contains(Outcome::Failed) || count.contains(Outcome::Uncovers) ? 1 : 0;
}

int run_command(std::string_view command, const Options& options) {
    const std::optional<MakeThermostat> make = controller_by_name(options.controller);
    if (!options.valid || !make) {
        return wrong_use(make ? "wrong option" : "unknown controller");
    }
    if (command == "random") {
        return run_random(options, *make);
    }
    if (command == "situations") {
        return run_situations(options, *make);
    }
    if (command == "uptime") {
        return run_uptime(options, *make);
    }
    if (command == "replay") {
        return run_replay(options, *make);
    }
    if (command == "compare") {
        return run_compare(options, *make);
    }
    const Variant variant{.name = options.controller, .make = *make, .changes = options.changes_a};
    if (command == "houses") {
        print_houses(std::cout, trial_of(options), variant);
        return 0;
    }
    if (command == "trace") {
        const int step_s = options.runs > 0 ? options.runs : 10;
        print_trace(std::cout, trial_of(options), variant, {options.from - 1, options.to, step_s});
        return 0;
    }
    if (command == "fixes") {
        return run_fixes(options, Campaign::Fixes);
    }
    if (command == "all-but-one") {
        return run_fixes(options, Campaign::AllButOne);
    }
    if (command == "pairs") {
        return run_fixes(options, Campaign::Pairs);
    }
    if (command == "blame") {
        const FaultTable table = fault_table(runs_for_fixes(options), options.jobs);
        std::cout << table.text;
        return table.all_listed ? 0 : 1;
    }
    if (command == "controllers") {
        std::cout << controller_names();
        return 0;
    }
    return wrong_use("unknown command");
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string_view> arguments{argv, argv + argc};
    if (arguments.size() < 2) {
        return wrong_use("no command");
    }
    return run_command(arguments[1], read_options(std::span{arguments}.subspan(2)));
}
