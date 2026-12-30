// Faults that the comparison would explain by what the thermostat says that it remembers, or by a fault that the
// original has at the same time. Each was missed by the judge before (review 3, musts 1 and 2).
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "controllers.h"
#include "core_adapter.h"
#include "fix_notes.h"
#include "planted_fault.h"
#include "simulation.h"
#include "situations.h"

namespace ot3::sim {
namespace {

constexpr double kHours = 9;
constexpr std::int64_t kFromMs = 6 * kHourMs;

Scenario after_a_lost_sensor() {
    return cold_house(kHours, Algorithm::Hybrid)
        .at(2 * kHourMs, Knob::BuiltinFault, 1)
        .at(5 * kHourMs / 2, Knob::BuiltinFault, 0);
}

Scenario after_a_lost_outside_value() {
    return cold_house(kHours, Algorithm::Hybrid)
        .at(0, Knob::OutsideSource, 2)
        .at(2 * kHourMs, Knob::OutsidePushFault, 1)
        .at(4 * kHourMs, Knob::OutsidePushFault, 0);
}

/// The memory and the flow change together, so that one explains the other.
Change remembers(float trim_k, float design_k, float flow_k) {
    return [trim_k, design_k, flow_k](const Moment& now, ThermostatState& state) {
        state.hybrid.trim_k += trim_k;
        state.hybrid.design_flow_c += design_k;
        hotter_by(flow_k)(now, state);
    };
}

void says_warm_outside(const Moment& /*now*/, ThermostatState& state) {
    constexpr float kWarmC = 20.0F;
    rest(state);
    state.hybrid.outside_long_c = kWarmC;
    state.hybrid_phase = HybridPhase::Limited;
}

/// 1 K an hour is less than one would see in a tick.
void creeps(const Moment& now, ThermostatState& state) {
    constexpr float kPerHourK = 1.0F;
    const auto hours = static_cast<float>(now.total_ms - kFromMs) / static_cast<float>(kHourMs);
    remembers(0.0F, kPerHourK * hours, kPerHourK * hours)(now, state);
}

void steady_water_of_60(const Moment& /*now*/, ThermostatState& state) {
    constexpr float kWaterC = 60.0F;
    state.hybrid.steady_flow_c = kWaterC;
    state.hybrid.lowest_flow_c = kWaterC;
}

void short_filter_is_colder(const Moment& now, ThermostatState& state) {
    constexpr float kColderK = 5.0F;
    state.hybrid.outside_short_c -= kColderK;
    hotter_by(kColderK)(now, state);
}

void other_room(const Moment& now, ThermostatState& state) {
    constexpr float kColderK = 0.5F;
    state.room_c -= kColderK;
    hotter_by(1.0F)(now, state);
}

TEST_CASE("a wrong memory does not explain a wrong output") {
    constexpr bool kByRule = true;
    const Scenario sensor = after_a_lost_sensor();
    const Scenario outside = after_a_lost_outside_value();
    check_found({
        {"B04", "too warm outside, says the slow filter", sensor, kFromMs, says_warm_outside, kByRule},
        {"B04", "trim and flow 5 K higher", sensor, kFromMs, remembers(5, 0, 4.75F), kByRule},
        {"B04", "learned flow 20 K higher", sensor, kFromMs, remembers(0, 20, 14), kByRule},
        {"B04", "steady water of 60 degrees", sensor, kFromMs, steady_water_of_60, kByRule},
        {"B06", "learned flow creeps up", outside, kFromMs, creeps, kByRule},
        {"B06", "short filter 5 K colder", outside, kFromMs, short_filter_is_colder, kByRule},
        {"B06", "another room value", outside, kFromMs, other_room, kByRule},
    });
}

/// Takes every pushed value that is far from the first one for a mistake, and keeps the first one (B62 done badly).
class KeepsTheFirstValue final : public Thermostat {
public:
    explicit KeepsTheFirstValue(std::unique_ptr<Thermostat> good) : good_(std::move(good)) {}
    void start(StartReason reason, const StepInput& first) override { good_->start(reason, first); }
    void step(const StepInput& input, std::vector<std::uint8_t>& to_stm32) override {
        constexpr float kFarK = 10.0F;
        StepInput changed = input;
        if (input.pushed_room_c) {
            kept_c_ = kept_c_ && std::abs(*input.pushed_room_c - *kept_c_) > kFarK ? kept_c_ : input.pushed_room_c;
            changed.pushed_room_c = kept_c_;
        }
        good_->step(changed, to_stm32);
    }
    [[nodiscard]] ThermostatState state() const override { return good_->state(); }

private:
    std::unique_ptr<Thermostat> good_;
    std::optional<float> kept_c_;
};

TEST_CASE("a pushed sensor that starts with a wrong value shows who never believes the right one") {
    const std::vector<Situation> all = situations(Algorithm::Pid, 1000);
    const auto found = std::ranges::find(all, "pushed sensor starts with ten minutes of 0.0", &Situation::name);
    REQUIRE(found != all.end());
    const RunResult faulty =
        run(found->scenario, [] { return std::make_unique<KeepsTheFirstValue>((*controller_by_name("core"))()); });
    CHECK_MESSAGE(std::ranges::count(faulty.violations, Rule::WarmRoomStops, &Violation::rule) > 0,
                  text_of(faulty.violations));
    CHECK(run(found->scenario, *controller_by_name("core")).violations.empty());
}

/// Spec 04, H9 (B186): the first value after a gap of more than 4 h counts for the whole gap in the long mean.
TEST_CASE("the long mean of the outside catches up after 5 h without a value, and not after 3 h") {
    const auto lost_for = [](double hours) {
        const std::int64_t back_ms = kHourMs + std::llround(hours * static_cast<double>(kHourMs));
        return cold_house(hours + 1.1, Algorithm::Hybrid)
            .at(0, Knob::OutsideSource, 2)
            .at(kHourMs, Knob::OutsidePushFault, 1)
            .at(back_ms, Knob::OutsidePushFault, 0)
            .at(back_ms - kMinuteMs, Knob::OutsideMeanC, 9);
    };
    const auto breaks = [](const Scenario& scenario, const Fixes& fixes) {
        const RunResult result = run(scenario, [fixes] { return std::make_unique<CoreThermostat>(fixes); });
        return std::ranges::count(result.violations, Rule::MemoryFollows, &Violation::rule) > 0;
    };
    const Fixes without = all_but(switches_named({"limit_needs_outside"}));
    CHECK_FALSE(breaks(lost_for(5), Fixes{}));
    CHECK(breaks(lost_for(5), without));
    CHECK_FALSE(breaks(lost_for(3), Fixes{}));
    CHECK_FALSE(breaks(lost_for(3), without));
}

/// Both sides set their trim anew when the target moves, each from its own demand: random day 10 with B06 was a false
/// alarm. A trim that is set wrongly in this moment is still found.
TEST_CASE("a new target sets the trim anew, but only to the right value") {
    constexpr bool kByRule = true;
    constexpr std::int64_t kNewTargetMs = 6 * kHourMs;
    const Scenario scenario =
        after_a_lost_outside_value().at(0, Knob::TargetC, 21.5).at(kNewTargetMs, Knob::TargetC, 17);
    const Change trim_too_high = [](const Moment& now, ThermostatState& state) {
        constexpr float kMoreK = 3.0F;
        remembers(kMoreK, 0.0F, kMoreK)(now, state);
    };
    check_found({{"B06", "trim 3 K too high after a new target", scenario, kNewTargetMs, trim_too_high, kByRule}});
}

TEST_CASE("a wrong integral does not explain a wrong output") {
    constexpr bool kByRule = true;
    const Scenario pid = cold_house(12, Algorithm::Pid)
                             .at(2 * kHourMs, Knob::BuiltinFault, 1)
                             .at(5 * kHourMs / 2, Knob::BuiltinFault, 0);
    const Change integral = [](const Moment& now, ThermostatState& state) {
        constexpr float kMoreK = 5.0F;
        state.integral_c += kMoreK;
        hotter_by(kMoreK)(now, state);
    };
    check_found({{"B04", "integral and flow 5 K higher", pid, kFromMs, integral, kByRule}});
}

/// The original breaks a rule at the same moment, and so does the fixed side: that is a failure all the same.
TEST_CASE("a rule that both break is a failure of the fixed side") {
    constexpr bool kByRule = true;
    constexpr std::int64_t kSilentMs = 2 * kHourMs;
    const Scenario failed = cold_house(5, Algorithm::Pid)
                                .at(0, Knob::HeatOnFailure, 1)
                                .at(0, Knob::FailureC, 35)
                                .at(kSilentMs, Knob::BuiltinFault, 1)
                                .at(3 * kHourMs, Knob::BuiltinFault, 0);
    const auto while_failed = [](const Change& change) {
        return [change](const Moment& now, ThermostatState& state) {
            if (state.room_failed) {
                change(now, state);
            }
        };
    };
    const Change of_60 = [](const Moment&, ThermostatState& state) {
        constexpr float kFlowC = 60.0F;
        state.flow_setpoint_c = kFlowC;
    };
    const Change off = [](const Moment&, ThermostatState& state) { rest(state); };
    const Scenario mode_off = cold_house(5, Algorithm::Pid)
                                  .at(0, Knob::RoomSource, 1)
                                  .at(0, Knob::HeatOnFailure, 1)
                                  .at(kHourMs, Knob::PushedFault, 1)
                                  .at(kSilentMs, Knob::Mode, 0)
                                  .at(3 * kHourMs, Knob::PushedFault, 0);
    const Change heats = [](const Moment&, ThermostatState& state) {
        constexpr float kFlowC = 80.0F;
        state.heating = true;
        state.flow_setpoint_c = kFlowC;
    };
    const Change every_second_minute = [heats](const Moment& now, ThermostatState& state) {
        if (now.total_ms / kMinuteMs % 2 == 0) {
            heats(now, state);
        }
    };
    check_found(
        {{"B04", "60 degrees with a failed sensor", failed, kSilentMs, while_failed(of_60), kByRule},
         {"B04", "no heating with a failed sensor", failed, kSilentMs, while_failed(off), kByRule},
         {"B02", "heats although off", mode_off, kSilentMs, heats, kByRule},
         {"B02", "heats in every second minute although off", mode_off, kSilentMs, every_second_minute, kByRule}});
}

}  // namespace
}  // namespace ot3::sim
