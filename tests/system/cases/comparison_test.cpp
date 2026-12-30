// The comparison of two controllers (decision 0006, point 2). The "fix" is a longer life of pushed values in the
// stand-in: 16 minutes instead of 2, as B47.
#include "comparison.h"

#include <doctest/doctest.h>

#include <functional>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

#include "controllers.h"
#include "random_scenario.h"
#include "tampered.h"

namespace ot3::sim {
namespace {

constexpr StandInOptions kOriginal{.pushed_values_last_16_minutes = false};
constexpr StandInOptions kFixed{.pushed_values_last_16_minutes = true};

FixNote note_of_b47() {
    return {.name = "B47",
            .may_act =
                [](const Truth& truth, const ThermostatState& /*state*/) {
                    constexpr std::int64_t kOldLimitMs = 120 * kSecondMs;
                    return truth.settings.room_source == RoomSource::Pushed && truth.room.silent_ms >= kOldLimitMs;
                },
            .equal_again = all_equal_after(30 * kMinuteMs)};
}

FixNote fixed_condition(bool may_act) {
    return {.name = "test",
            .may_act = [may_act](const Truth& /*truth*/, const ThermostatState& /*state*/) { return may_act; },
            .equal_again = all_equal_after(0)};
}

constexpr int kTickMs = 250;  // as in the long program

/// Pushed values are missing for eight minutes in the middle of three hours.
Scenario gap() {
    Scenario scenario;
    scenario.start_unix_s = 1799918400;
    scenario.duration_ms = 3 * kHourMs;
    scenario.at(0, Knob::TickMs, kTickMs).at(0, Knob::RoomSource, 1).at(0, Knob::Algorithm, 2);
    scenario.at(0, Knob::RoomStartC, 16);
    return scenario.at(kHourMs, Knob::PushedFault, 1).at(kHourMs + 8 * kMinuteMs, Knob::PushedFault, 0);
}

TEST_CASE("equal controllers give equal runs") {
    RandomPlan plan;
    plan.duration_ms = 6 * kHourMs;
    plan.tick_ms = kTickMs;
    const Comparison result =
        compare(random_scenario(5, plan), stand_in(kFixed), stand_in(kFixed), fixed_condition(false), Rooms::Own);
    CHECK(result.outcome() == Outcome::NotTested);  // no difference, but no condition either
    CHECK_FALSE(result.differed);
    CHECK(result.original.fingerprint == result.fixed.fingerprint);
}

TEST_CASE("a clean fix differs only when it may, and meets the original again") {
    const Comparison result = compare(gap(), stand_in(kOriginal), stand_in(kFixed), note_of_b47(), Rooms::Shared);
    CAPTURE(text_of(result));
    CHECK(result.acted);
    CHECK(result.differed);
    CHECK(result.outcome() == Outcome::Passed);
}

TEST_CASE("a side effect before the condition is found") {
    StandInOptions careless = kFixed;
    careless.fix_has_side_effect = true;
    const Comparison result = compare(gap(), stand_in(kOriginal), stand_in(careless), note_of_b47(), Rooms::Shared);
    CHECK(result.outcome() == Outcome::Failed);
    REQUIRE(result.side_effect);
    CHECK(result.side_effect->at_ms < kHourMs);  // before the sensor is lost
}

TEST_CASE("a trace that stays after the condition is found") {
    StandInOptions careless = kFixed;
    careless.fix_leaves_trace = true;
    const Comparison result = compare(gap(), stand_in(kOriginal), stand_in(careless), note_of_b47(), Rooms::Shared);
    CHECK_FALSE(result.side_effect);
    REQUIRE(result.not_equal_again);
    CHECK(result.not_equal_again->at_ms > kHourMs + 35 * kMinuteMs);
}

TEST_CASE("a rule that only the fixed side breaks counts, one that both break does not") {
    const StandInOptions faulty{.mistake = Mistake::HeatingBitStuck};
    const Scenario scenario = gap().at(0, Knob::TargetC, 10).at(10 * kMinuteMs, Knob::TargetC, 21);
    const Comparison worse = compare(scenario, stand_in(kFixed), stand_in(faulty), fixed_condition(true), Rooms::Own);
    CHECK(worse.outcome() == Outcome::Failed);
    CHECK(worse.new_violations.size() == 1);
    const Comparison same = compare(scenario, stand_in(faulty), stand_in(faulty), fixed_condition(true), Rooms::Own);
    CHECK(same.new_violations.empty());
    CHECK(same.kept_violations.size() == 1);
}

struct Trace {
    std::string_view aspect;  ///< that has to be named
    std::function<void(const Moment&, ThermostatState&)> state;
    std::function<void(Word&)> word;
};

/// Each of them changes one aspect only, and most of them have no effect on the heating.
std::vector<Trace> traces() {
    constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();
    std::vector<Trace> list;
    list.push_back({"room", [](const Moment&, ThermostatState& state) { state.room_c += 0.3F; }, {}});
    list.push_back({"room", [](const Moment&, ThermostatState& state) { state.room_c = kUnknown; }, {}});
    list.push_back({"output", [](const Moment&, ThermostatState& state) { state.room_failed = true; }, {}});
    list.push_back({"output", [](const Moment&, ThermostatState& state) { state.hot_water = true; }, {}});
    list.push_back({"output", [](const Moment&, ThermostatState& state) { state.link_lost = true; }, {}});
    list.push_back({"output", [](const Moment&, ThermostatState& state) { state.window_open = true; }, {}});
    list.push_back({"integral", [](const Moment&, ThermostatState& state) { state.integral_c += 20.0F; }, {}});
    list.push_back({"output",
                    [](const Moment&, ThermostatState& state) { state.flow_setpoint_c += state.heating ? 0.9F : 0.0F; },
                    {}});
    list.push_back({"output",
                    [](const Moment& now, ThermostatState& state) {
                        if (now.running_ms % (3 * kMinuteMs) < 90 * kSecondMs) {
                            state.heating = false;
                            state.flow_setpoint_c = static_cast<float>(kIdleFlowC);
                        }
                    },
                    {}});
    list.push_back({"ID 14 on the line", {}, [](Word& word) {
                        word.data = word.id == data_id::kMaxModulation ? std::uint16_t{0} : word.data;
                    }});
    list.push_back({"ID 0 on the line", {}, [](Word& word) {
                        constexpr std::uint16_t kSecondCircuit = 0x1000;
                        word.data |= word.id == data_id::kStatus ? kSecondCircuit : std::uint16_t{0};
                    }});
    list.push_back({"ID 16 on the line", {}, [](Word& word) {  // it is not sent any more
                        word.id = word.id == data_id::kRoomSetpoint ? data_id::kRoomTemperature : word.id;
                    }});
    return list;
}

TEST_CASE("every kind of trace is found") {
    const Tampering no_hot_water{
        .name = {}, .state = [](const Moment&, ThermostatState& state) { state.hot_water = false; }, .word = {}};
    for (const Trace& trace : traces()) {
        // It begins two minutes after the condition, and stays for ever.
        constexpr std::int64_t kFromMs = 70 * kMinuteMs;
        const Tampering fault{.name = {},
                              .state =
                                  [&trace](const Moment& now, ThermostatState& state) {
                                      if (trace.state && now.total_ms > kFromMs) {
                                          trace.state(now, state);
                                      }
                                  },
                              .word =
                                  [&trace](const Moment& now, Word& word) {
                                      if (trace.word && now.total_ms > kFromMs) {
                                          trace.word(word);
                                      }
                                  }};
        const Comparison result =
            compare(gap().at(0, Knob::TickMs, 1000), tampered(stand_in(kOriginal), no_hot_water),
                    tampered(tampered(stand_in(kFixed), no_hot_water), fault), note_of_b47(), Rooms::Shared);
        CAPTURE(trace.aspect);
        REQUIRE(result.not_equal_again);
        CHECK(result.not_equal_again->text.starts_with(trace.aspect));
        CHECK(result.outcome() == Outcome::Failed);
    }
}

TEST_CASE("a run that could not show a trace does not count as passed") {
    const Scenario no_gap = gap().at(0, Knob::RoomSource, 0);
    const Comparison never = compare(no_gap, stand_in(kOriginal), stand_in(kFixed), note_of_b47(), Rooms::Shared);
    CHECK_FALSE(never.acted);
    CHECK(never.outcome() == Outcome::NotTested);
    CHECK(never.looked_at_ms == decltype(never.looked_at_ms){});  // and no hours count for it
    Scenario short_run = gap();
    short_run.duration_ms = kHourMs + 20 * kMinuteMs;
    const Comparison too_short =
        compare(short_run, stand_in(kOriginal), stand_in(kFixed), note_of_b47(), Rooms::Shared);
    CHECK(too_short.acted);
    CHECK(too_short.outcome() == Outcome::NotTested);
    CHECK(too_short.looked_at_ms == decltype(too_short.looked_at_ms){});
    const Comparison own_rooms = compare(gap(), stand_in(kOriginal), stand_in(kFixed), note_of_b47(), Rooms::Own);
    CHECK(own_rooms.outcome() == Outcome::NotTested);
}

TEST_CASE("a rule that the original breaks early does not hide a later break") {
    const auto cold_until = [](std::int64_t until_ms, std::int64_t again_from_ms) {
        return Tampering{.name = {},
                         .state =
                             [until_ms, again_from_ms](const Moment& now, ThermostatState& state) {
                                 if (now.total_ms < until_ms || now.total_ms > again_from_ms) {
                                     state.heating = false;
                                     state.flow_setpoint_c = static_cast<float>(kIdleFlowC);
                                 }
                             },
                         .word = {}};
    };
    Scenario scenario = gap().at(0, Knob::RoomSource, 0);
    scenario.duration_ms = 5 * kHourMs;
    const std::int64_t never_again = 100 * kHourMs;
    const Comparison result =
        compare(scenario, tampered(stand_in(kFixed), cold_until(30 * kMinuteMs, never_again)),
                tampered(stand_in(kFixed), cold_until(30 * kMinuteMs, 2 * kHourMs)), fixed_condition(true), Rooms::Own);
    CHECK(result.kept_violations.size() == 1);
    CHECK(result.new_violations.size() == 1);
}

}  // namespace
}  // namespace ot3::sim
