#include "campaign.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <optional>
#include <thread>

namespace ot3::sim {

void in_parallel(int count, int jobs, const std::function<void(int)>& work) {
    std::atomic<int> next{0};
    const auto worker = [&next, count, &work] {
        for (int i = next++; i < count; i = next++) {
            work(i);
        }
    };
    std::vector<std::jthread> threads;
    for (int job = 1; job < std::min(jobs, count); ++job) {
        threads.emplace_back(worker);
    }
    worker();
}

std::vector<Failure> check_all(int count, const std::function<Situation(int)>& nth, const MakeThermostat& make,
                               int jobs) {
    std::vector<std::optional<Failure>> results(static_cast<std::size_t>(count));  // one place each, so no lock
    in_parallel(count, jobs, [&results, &nth, &make](int i) {
        Situation situation = nth(i);
        RunResult result = run(situation.scenario, make);
        if (!result.violations.empty()) {
            results[static_cast<std::size_t>(i)] =
                Failure{std::move(situation), std::move(result.violations), std::move(result.last_minutes)};
        }
    });
    std::vector<Failure> failures;
    for (std::optional<Failure>& result : results) {
        if (result) {
            failures.push_back(std::move(*result));
        }
    }
    return failures;
}

std::vector<Failure> check_all(const std::vector<Situation>& list, const MakeThermostat& make, int jobs) {
    return check_all(
        static_cast<int>(list.size()), [&list](int i) { return list[static_cast<std::size_t>(i)]; }, make, jobs);
}

std::string text_of(const std::vector<Failure>& failures) {
    std::string text;
    for (const Failure& failure : failures) {
        text += failure.situation.name + "\n" + text_of(failure.violations);
    }
    return text;
}

}  // namespace ot3::sim
