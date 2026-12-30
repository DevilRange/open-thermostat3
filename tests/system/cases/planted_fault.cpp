#include "planted_fault.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <utility>

#include "core_adapter.h"
#include "fix_notes.h"
#include "known_faults.h"

namespace ot3::sim {

namespace {

constexpr float kHottestC = 80.0F;
constexpr int kTickMs = 1000;  // the filters of the thermostat count on one pass in a second

}  // namespace

Scenario cold_house(double hours, Algorithm algorithm) {
    constexpr std::int64_t kStart = 1799918400;
    Scenario scenario;
    scenario.start_unix_s = kStart;
    scenario.duration_ms = std::llround(hours * static_cast<double>(kHourMs));
    return scenario.at(0, Knob::TickMs, kTickMs)
        .at(0, Knob::RoomStartC, 17)
        .at(0, Knob::OutsideMeanC, -3)
        .at(0, Knob::Algorithm, static_cast<double>(algorithm));
}

Change hotter_by(float kelvin) {
    return [kelvin](const Moment&, ThermostatState& state) {
        constexpr float kLowestC = 11.0F;
        state.flow_setpoint_c =
            state.heating ? std::clamp(state.flow_setpoint_c + kelvin, kLowestC, kHottestC) : state.flow_setpoint_c;
    };
}

void rest(ThermostatState& state) {
    state.heating = false;
    state.flow_setpoint_c = static_cast<float>(kIdleFlowC);
}

Change pauses(int pause, int period) {
    return [pause, period](const Moment& now, ThermostatState& state) {
        if (now.total_ms % (period * kMinuteMs) < pause * kMinuteMs) {
            rest(state);
        }
    };
}

namespace {

/// All in the same scenario, together with the same fixes.
std::vector<Comparison> with_faults(std::span<const Planted> list, const std::vector<std::string>& bugs) {
    const std::vector<Switch> fix = switches_named(bugs);
    const MakeThermostat original = [] { return std::make_unique<CoreThermostat>(kNoFixes); };
    const MakeThermostat fixed = [fixes = only_these(fix)] { return std::make_unique<CoreThermostat>(fixes); };
    std::vector<MakeThermostat> faulty;
    for (const Planted& planted : list) {
        const Tampering fault{.name = planted.fault,
                              .state =
                                  [&planted](const Moment& now, ThermostatState& state) {
                                      if (planted.change && now.total_ms > planted.from_ms) {
                                          planted.change(now, state);
                                      }
                                  },
                              .word = {}};
        faulty.push_back(tampered(fixed, fault));
    }
    return compare_all(list.front().scenario, original, faulty, note_for(fix), Rooms::Shared);
}

Comparison with_fault(const Planted& planted, const std::vector<std::string>& bugs) {
    return with_faults({&planted, 1}, bugs).front();
}

void check_faulty(const Planted& planted, const Comparison& faulty) {
    CAPTURE(planted.bug);
    CAPTURE(planted.fault);
    CHECK_MESSAGE((planted.by_rule ? !faulty.broken().empty() : faulty.not_equal_again.has_value()), text_of(faulty));
    CHECK(faulty.outcome() == Outcome::Failed);
}

/// The same fix in the same scenario once without a fault.
void check_clean(const Planted& planted, const Comparison& good) {
    CAPTURE(planted.bug);
    CAPTURE(planted.scenario.duration_ms);
    CHECK_MESSAGE(good.new_violations.empty(), text_of(good));
    if (planted.known.empty()) {
        CHECK_MESSAGE(good.outcome() == Outcome::Passed, text_of(good));
        return;
    }
    CHECK(good.acted);
    CHECK(good.equal_again_seen);
    CHECK(std::ranges::all_of(good.kept_violations,
                              [&planted](const Violation& each) { return is_listed(each.rule, planted.known); }));
    const Comparison repaired = with_fault(planted, {planted.bug, planted.known});
    CHECK_MESSAGE(repaired.outcome() != Outcome::Failed, text_of(repaired));
}

}  // namespace

void check_found(const std::vector<Planted>& list) {
    for (auto first = list.begin(); first != list.end();) {
        const auto last = std::find_if(first, list.end(), [first](const Planted& each) {
            return each.bug != first->bug || each.known != first->known || !(each.scenario == first->scenario);
        });
        std::vector<Planted> group(first, last);
        Planted clean = *first;
        clean.change = nullptr;
        group.push_back(clean);
        const std::vector<Comparison> results = with_faults(group, {clean.bug});
        for (std::size_t i = 0; i + 1 < group.size(); ++i) {
            check_faulty(group[i], results[i]);
        }
        check_clean(clean, results.back());
        first = last;
    }
}

}  // namespace ot3::sim
