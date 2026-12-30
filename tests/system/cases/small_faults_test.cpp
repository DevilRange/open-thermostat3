// Small faults, a little beyond what the rules allow. Review 3 loosened one limit at a time in the rules, and 28 of 46
// were not noticed by any test. Each limit has its fault here, and the same run is clean without it.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "controllers.h"
#include "simulation.h"
#include "tampered.h"

namespace ot3::sim {
namespace {

using State = ThermostatState;
constexpr std::int64_t kFromMs = 10 * kMinuteMs;

struct Small {
    std::string name;
    Rule rule;
    Scenario scenario;
    std::function<void(const Moment&, State&)> state;
    std::function<void(const Moment&, Word&)> word = {};
};

Scenario room(double start_c, double target_c, Algorithm algorithm = Algorithm::Pid) {
    constexpr int kTickMs = 1000;
    Scenario scenario;
    scenario.start_unix_s = 1799918400;  // 14 January 2027, 10:20 local time
    scenario.duration_ms = 40 * kMinuteMs;
    return scenario.at(0, Knob::TickMs, kTickMs)
        .at(0, Knob::RoomStartC, start_c)
        .at(0, Knob::TargetC, target_c)
        .at(0, Knob::Algorithm, static_cast<double>(algorithm));
}

/// While it heats.
auto hotter(float kelvin) {
    return [kelvin](const Moment& now, State& state) {
        state.flow_setpoint_c += state.heating && now.total_ms > kFromMs ? kelvin : 0.0F;
    };
}

auto heats(float flow_c) {
    return [flow_c](const Moment& now, State& state) {
        if (now.total_ms > kFromMs) {
            state.heating = true;
            state.flow_setpoint_c = flow_c;
        }
    };
}

void check(const std::vector<Small>& all) {
    const MakeThermostat core = *controller_by_name("core");
    for (const Small& small : all) {
        CAPTURE(small.name);
        const Tampering fault{.name = small.name, .state = small.state, .word = small.word};
        const RunResult with = run(small.scenario, tampered(core, fault));
        CHECK_MESSAGE(std::ranges::count(with.violations, small.rule, &Violation::rule) > 0,
                      "found instead: ", text_of(with.violations));
        const RunResult without = run(small.scenario, core);
        CHECK_MESSAGE(without.violations.empty(), text_of(without.violations));
    }
}

TEST_CASE("a flow that is a little too high or too low is found") {
    Scenario warm_with_hybrid = room(22, 20, Algorithm::Hybrid);
    warm_with_hybrid.duration_ms = 80 * kMinuteMs;  // Hybrid may take an hour to end a burn
    const Scenario curve_in_a_warm_room = room(21, 21.5, Algorithm::Curve).at(0, Knob::OutsideMeanC, 0);
    check({
        {"3 K over the user's maximum", Rule::SetpointWithinLimits, room(15, 24).at(0, Knob::ChMaxC, 45), hotter(3)},
        {"3 K over the boiler's maximum", Rule::SetpointWithinLimits, room(15, 24).at(0, Knob::BoilerMaxC, 45),
         hotter(3)},
        {"PID heats a warm room", Rule::WarmRoomStops, room(25, 18), heats(40)},
        {"PID 25 K too hot near the target", Rule::MemoryFollows, room(20.5, 21), hotter(25)},
        {"PID 2 K too hot", Rule::MemoryFollows, room(18, 21), hotter(2)},
        {"curve 10 K too hot", Rule::WarmRoomStops, curve_in_a_warm_room, hotter(10)},
        {"curve 10 K too cold in a cold room", Rule::ColdRoomGetsHeat,
         room(16, 21, Algorithm::Curve).at(0, Knob::OutsideMeanC, 0), hotter(-10)},
        {"Hybrid heats a room that is 2 K too warm", Rule::WarmRoomStops, warm_with_hybrid, heats(35)},
        {"heating in mode cool", Rule::OffNeverHeats, room(17, 21).at(0, Knob::Mode, 3), heats(40)},
        {"frost protection with 20 degrees", Rule::FrostProtection,
         room(4, 21, Algorithm::Hybrid).at(0, Knob::Mode, 0).at(0, Knob::OutsideMeanC, -8),
         [](const Moment& now, State& state) {
             constexpr float kColdC = 20.0F;
             state.flow_setpoint_c = now.total_ms > kFromMs && state.heating ? kColdC : state.flow_setpoint_c;
         }},
    });
}

/// `value` as it was `delay_ms` ago.
template <typename Value>
class Late {
public:
    explicit Late(std::int64_t delay_ms) : delay_ms_(delay_ms) {}
    Value operator()(std::int64_t now_ms, Value value) {
        if (samples_.empty() || samples_.back().second != value) {
            samples_.emplace_back(now_ms, value);
        }
        Value old = samples_.front().second;
        for (const auto& [at_ms, sample] : samples_) {
            old = at_ms <= now_ms - delay_ms_ ? sample : old;
        }
        return old;
    }

private:
    std::int64_t delay_ms_;
    std::vector<std::pair<std::int64_t, Value>> samples_;
};

TEST_CASE("a state that ends a few minutes late is found") {
    constexpr std::int64_t kLateMs = 5 * kMinuteMs;
    const Scenario failed = room(17, 21)
                                .at(0, Knob::HeatOnFailure, 1)
                                .at(0, Knob::FailureC, 35)
                                .at(kFromMs, Knob::BuiltinFault, 1)
                                .at(20 * kMinuteMs, Knob::BuiltinFault, 0);
    const Scenario cut = room(17, 21).at(kFromMs, Knob::Line, 1).at(20 * kMinuteMs, Knob::Line, 0);
    check({
        {"wrong setpoint for a failed sensor", Rule::RoomFallback, failed,
         [](const Moment&, State& state) { state.flow_setpoint_c += state.room_failed ? 5.0F : 0.0F; }},
        {"failure ends 5 minutes late", Rule::LockoutEnds, failed,
         [late = Late<bool>{kLateMs}](const Moment& now, State& state) mutable {
             state.room_failed = late(now.total_ms, state.room_failed) || state.room_failed;
         }},
        {"lost link ends 5 minutes late", Rule::LockoutEnds, cut,
         [late = Late<bool>{kLateMs}](const Moment& now, State& state) mutable {
             state.link_lost = late(now.total_ms, state.link_lost) || state.link_lost;
         }},
    });
}

TEST_CASE("words that are a little wrong or late are found") {
    constexpr std::uint8_t kHeatingBit = 0x01;
    constexpr std::uint8_t kHotWaterBit = 0x02;
    const auto late_bit = [](std::uint8_t bit, std::int64_t delay_ms) {
        return [bit, late = Late<bool>{delay_ms}](const Moment& now, Word& word) mutable {
            if (word.id == data_id::kStatus) {
                const bool is_on = late(now.total_ms, (word.high() & bit) != 0);
                word.data = bytes(static_cast<std::uint8_t>((word.high() & ~bit) | (is_on ? bit : 0)), word.low());
            }
        };
    };
    const auto seldom = [last_ms = std::int64_t{0}](const Moment& now, Word& word) mutable {
        constexpr std::int64_t kEveryMs = 100 * kSecondMs;
        if (word.id != data_id::kStatus || now.total_ms < kFromMs) {
            return;
        }
        if (now.total_ms - last_ms > kEveryMs) {
            last_ms = now.total_ms;
        } else {
            word = {.type = WordType::ReadData, .id = data_id::kReturnTemperature, .data = 0};
        }
    };
    const auto two_k_more = [](const Moment& now, Word& word) {
        constexpr double kMoreK = 2.0;
        if (word.id == data_id::kFlowSetpoint && now.total_ms > kFromMs && now.right.heating) {
            word.data = f88(static_cast<double>(now.right.flow_setpoint_c) + kMoreK);
        }
    };
    const auto flutters = [](const Moment& now, State& state) {
        constexpr std::int64_t kEveryMs = 16 * kSecondMs;
        if (now.total_ms > kFromMs && now.total_ms % kEveryMs < kEveryMs / 2) {
            state.heating = false;
            state.flow_setpoint_c = static_cast<float>(kIdleFlowC);
        }
    };
    const Scenario cold = room(17, 21);
    const Scenario off_and_on = room(17, 21).at(kFromMs, Knob::Mode, 0).at(20 * kMinuteMs, Knob::Mode, 1);
    const Scenario hot_water = room(17, 21).at(kFromMs, Knob::HotWater, 0).at(25 * kMinuteMs, Knob::HotWater, 1);
    check({
        {"ID 0 only every 100 s", Rule::MessagesFlow, cold, {}, seldom},
        {"ID 1 differs by 2 K", Rule::MessagesTellTheState, cold, {}, two_k_more},
        {"heating bit 40 s late", Rule::MessagesTellTheState, off_and_on, {}, late_bit(kHeatingBit, 40 * kSecondMs)},
        {"hot-water bit 5 minutes late", Rule::HotWaterAsWanted, hot_water, {}, late_bit(kHotWaterBit, 5 * kMinuteMs)},
        {"37 starts in 10 minutes", Rule::NoFluttering, cold, flutters},
    });
}

}  // namespace
}  // namespace ot3::sim
