#include "known_faults.h"

#include <algorithm>
#include <iomanip>
#include <iterator>
#include <map>
#include <sstream>
#include <utility>

#include "campaign.h"
#include "core_adapter.h"
#include "fix_campaign.h"

namespace ot3::sim {

namespace {

MakeThermostat core_with(const Fixes& fixes) {
    return [fixes] { return std::make_unique<CoreThermostat>(fixes); };
}

std::vector<Violation> broken_with(const Scenario& scenario, std::span<const Switch> on) {
    return compare_with(scenario, on).broken();
}

std::vector<Switch> all_of(const std::vector<std::vector<Switch>>& groups, std::size_t but) {
    std::vector<Switch> all;
    for (std::size_t i = 0; i < groups.size(); ++i) {
        all = i == but ? all : joined(all, groups[i]);
    }
    return all;
}

/// Those that are on the list for these rules: most runs need no others.
std::vector<std::vector<Switch>> listed_for(const std::vector<Violation>& broken,
                                            const std::vector<std::vector<Switch>>& groups) {
    std::vector<std::vector<Switch>> some;
    std::ranges::copy_if(groups, std::back_inserter(some), [&broken](const std::vector<Switch>& group) {
        return std::ranges::any_of(broken,
                                   [&group](const Violation& each) { return is_listed(each.rule, group.front().bug); });
    });
    return some;
}

}  // namespace

bool is_listed(Rule rule, std::string_view bug, std::string_view with) {
    return std::ranges::any_of(listed_faults(), [rule, bug, with](const ListedFault& one) {
        return one.rule == rule && one.bug == bug && one.with == with;
    });
}

Comparison compare_with(const Scenario& scenario, std::span<const Switch> together) {
    const FixNote note = note_for(together);
    return compare(scenario, core_with(kNoFixes), core_with(only_these(together)), note, Rooms::Shared);
}

std::vector<Switch> joined(std::span<const Switch> together, std::span<const Switch> more) {
    std::vector<Switch> all(together.begin(), together.end());
    std::ranges::copy_if(more, std::back_inserter(all), [together](const Switch& one) {
        return std::ranges::find(together, one.name, &Switch::name) == together.end();
    });
    return all;
}

std::vector<std::vector<Switch>> possible_partners(const Scenario& scenario, std::span<const Switch> together) {
    const std::vector<bool> met = conditions_met({{"", scenario}}, 1).front();
    std::vector<std::vector<Switch>> groups = fix_groups();
    groups.pop_back();  // all together
    std::erase_if(groups, [&met, together](const std::vector<Switch>& group) {
        return std::ranges::none_of(group, [&met, together](const Switch& one) {
            const auto place = std::ranges::find(switches(), one.name, &Switch::name) - switches().begin();
            const bool is_on = std::ranges::find(together, one.name, &Switch::name) != together.end();
            return !is_on && met[static_cast<std::size_t>(place)];
        });
    });
    return groups;
}

OriginalFaults faults_of_original(const Scenario& scenario) {
    OriginalFaults found;
    const std::vector<Violation> broken = broken_with(scenario, {});
    if (broken.empty()) {
        return found;
    }
    std::vector<std::vector<Switch>> groups = possible_partners(scenario, {});
    // Those that need others first, so that a rule is laid to the fix that ends it, not to one that comes with it.
    std::ranges::stable_sort(groups, std::ranges::greater{}, &std::vector<Switch>::size);
    std::vector<std::vector<Switch>> listed = listed_for(broken, groups);
    if (!listed.empty() && broken_with(scenario, all_of(listed, listed.size())).empty()) {
        groups = std::move(listed);
    } else if (const std::vector<Violation> left = broken_with(scenario, all_of(groups, groups.size()));
               !left.empty()) {
        found.problem = "not ended by the other fixes:\n" + text_of(left);
        return found;
    }
    for (std::size_t i = 0; i < groups.size();) {
        const std::vector<Violation> without = broken_with(scenario, all_of(groups, i));
        if (without.empty()) {
            groups.erase(groups.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        for (const Violation& violation : without) {
            found.faults.push_back(
                {.rule = violation.rule, .bug = std::string{groups[i].front().bug}, .example = violation.text});
        }
        ++i;
    }
    found.fixes = std::move(groups);
    return found;
}

FaultTable fault_table(const std::vector<Situation>& list, int jobs) {
    std::vector<OriginalFaults> found(list.size());
    in_parallel(static_cast<int>(list.size()), jobs, [&found, &list](int i) {
        const auto index = static_cast<std::size_t>(i);
        found[index] = faults_of_original(list[index].scenario);
    });
    struct Entry {
        int runs = 0;
        std::string example;
    };
    std::map<std::pair<Rule, std::string>, Entry> entries;
    std::ostringstream text;
    bool all_listed = true;
    for (std::size_t i = 0; i < list.size(); ++i) {
        for (const OriginalFaults::Fault& fault : found[i].faults) {
            Entry& entry = entries[{fault.rule, fault.bug}];
            entry.example = entry.runs++ == 0 ? list[i].name + ": " + fault.example : entry.example;
        }
        if (!found[i].problem.empty()) {
            text << list[i].name << ": " << found[i].problem;
            all_listed = false;
        }
    }
    for (const auto& [key, entry] : entries) {
        const bool listed = is_listed(key.first, key.second);
        all_listed = all_listed && listed;
        text << std::setw(5) << entry.runs << "  " << (listed ? "listed      " : "NOT LISTED  ") << name_of(key.first)
             << " | " << key.second << " | " << entry.example << "\n";
    }
    return {.text = text.str(), .all_listed = all_listed};
}

}  // namespace ot3::sim
