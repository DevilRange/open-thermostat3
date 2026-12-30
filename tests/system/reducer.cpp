#include "reducer.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace ot3::sim {

namespace {

constexpr std::int64_t kShortestGapMs = kSecondMs;

class Reducer {
public:
    Reducer(Scenario failing, const StillFails& still_fails, std::size_t most_runs)
        : best_(std::move(failing)), still_fails_(still_fails), most_runs_(most_runs) {}

    ReducedScenario result() {
        bool changed = true;
        while (changed && runs_ < most_runs_) {
            changed = shorten();
            changed = drop_events() || changed;
            changed = close_gaps() || changed;
        }
        return {.scenario = best_, .runs = runs_};
    }

private:
    bool try_out(Scenario candidate) {
        if (runs_ >= most_runs_ || candidate == best_) {
            return false;
        }
        ++runs_;
        if (!still_fails_(candidate)) {
            return false;
        }
        best_ = std::move(candidate);
        return true;
    }

    /// Finds the shortest duration by halving, to a second.
    bool shorten() {
        const std::int64_t before_ms = best_.duration_ms;
        std::int64_t too_short_ms = 0;
        while (best_.duration_ms - too_short_ms > kSecondMs && runs_ < most_runs_) {
            Scenario candidate = best_;
            candidate.duration_ms = (too_short_ms + best_.duration_ms) / 2 / kSecondMs * kSecondMs;
            const std::int64_t tried_ms = candidate.duration_ms;
            std::erase_if(candidate.events, [tried_ms](const Event& event) { return event.at_ms >= tried_ms; });
            if (!try_out(std::move(candidate))) {
                too_short_ms = std::max(tried_ms, too_short_ms + kSecondMs);
            }
        }
        return best_.duration_ms < before_ms;
    }

    /// Leaves out groups of events, first half of them at a time, at last single ones.
    bool drop_events() {
        bool changed = false;
        for (std::size_t size = std::max<std::size_t>(1, best_.events.size() / 2); size > 0; size /= 2) {
            std::size_t first = 0;
            while (first < best_.events.size() && runs_ < most_runs_) {
                Scenario candidate = best_;
                const std::size_t last = std::min(first + size, candidate.events.size());
                candidate.events.erase(std::next(candidate.events.begin(), static_cast<std::ptrdiff_t>(first)),
                                       std::next(candidate.events.begin(), static_cast<std::ptrdiff_t>(last)));
                if (try_out(std::move(candidate))) {
                    changed = true;
                } else {
                    first += size;
                }
            }
        }
        return changed;
    }

    /// Moves every event after the start closer to the one before it, together with all that follow. The duration
    /// stays: a fault may need longer to show itself at another time, and shorten() cuts what is too much.
    bool close_gaps() {
        bool changed = false;
        for (std::size_t i = 0; i < best_.events.size(); ++i) {
            while (halve_gap(i)) {
                changed = true;
            }
        }
        return changed;
    }

    bool halve_gap(std::size_t index) {
        const std::int64_t before_ms = index == 0 ? 0 : best_.events[index - 1].at_ms;
        const std::int64_t gap_ms = best_.events[index].at_ms - before_ms;
        if (gap_ms <= kShortestGapMs) {
            return false;
        }
        const std::int64_t less_ms = (gap_ms + 1) / 2 / kSecondMs * kSecondMs;
        if (less_ms == 0) {
            return false;
        }
        Scenario candidate = best_;
        for (std::size_t i = index; i < candidate.events.size(); ++i) {
            candidate.events[i].at_ms -= less_ms;
        }
        return try_out(std::move(candidate));
    }

    Scenario best_;
    const StillFails& still_fails_;
    std::size_t most_runs_;
    std::size_t runs_ = 0;
};

}  // namespace

ReducedScenario reduce(const Scenario& failing, const StillFails& still_fails, std::size_t most_runs) {
    return Reducer{failing, still_fails, most_runs}.result();
}

StillFails breaks_rule(const MakeThermostat& make, Rule rule) {
    return [make, rule](const Scenario& scenario) {
        Simulation simulation{scenario, make};
        while (!simulation.finished() && !simulation.rules().broken(rule)) {
            simulation.tick();
        }
        return simulation.rules().broken(rule);
    };
}

}  // namespace ot3::sim
