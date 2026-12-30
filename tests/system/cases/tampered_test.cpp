// Faults that a reviewer planted: each does harm in the house, and most were silent at first. Every one must be caught
// by the rule that is meant for it, and the same run must be clean without it.
#include "tampered.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "controllers.h"
#include "reducer.h"
#include "simulation.h"
#include "situations.h"

namespace ot3::sim {
namespace {

using State = ThermostatState;

struct Planted {
    Tampering fault;
    Rule rule;
    Scenario scenario;
};

Scenario hours(double count, int tick_ms = 1000) {
    Scenario scenario;
    scenario.start_unix_s = 1799918400;  // 14 January 2027, 10:20 local time
    scenario.duration_ms = std::llround(count * static_cast<double>(kHourMs));
    return scenario.at(0, Knob::TickMs, tick_ms);
}

Scenario cold_day(double count = 4) {
    return hours(count).at(0, Knob::RoomStartC, 17).at(0, Knob::OutsideMeanC, -3);
}

void heat(State& state, double flow_c) {
    state.heating = true;
    state.flow_setpoint_c = static_cast<float>(flow_c);
}

void rest(State& state) {
    state.heating = false;
    state.flow_setpoint_c = static_cast<float>(kIdleFlowC);
}

/// Other bits of ID 0.
void set_bits(Word& word, int added, int removed) {
    if (word.id == data_id::kStatus) {
        word.data = bytes(static_cast<std::uint8_t>((word.high() & ~removed) | added), 0);
    }
}

void set_flow(Word& word, double flow_c) {
    if (word.id == data_id::kFlowSetpoint) {
        word.data = f88(flow_c);
    }
}

void set_value(Word& word, std::uint8_t id, std::uint8_t value) {
    if (word.id == id) {
        word.type = WordType::WriteData;
        word.data = bytes(value, 0);
    }
}

bool good_room(const Moment& now) {
    constexpr std::int64_t kSettledMs = 200 * kSecondMs;
    return now.input.settings.mode == HeatingMode::Heat && !now.right.link_lost && !now.right.room_failed &&
           now.running_ms > kSettledMs;
}

std::vector<Planted> faults_on_the_line() {
    Scenario restarts = hours(1, 100).at(0, Knob::Mode, 0);
    for (int i = 1; i < 25; ++i) {
        restarts.at(i * 2 * kMinuteMs, Knob::RestartS, 0);
    }
    return {
        {{"link lost: the line goes on with heating at 60 C",
          {},
          [](const Moment& now, Word& word) {
              if (now.right.link_lost) {
                  set_bits(word, 1, 0);
                  set_flow(word, 60);
              }
          }},
         Rule::MessagesTellTheState,
         hours(3, 250).at(kHourMs, Knob::Line, 2).at(2 * kHourMs, Knob::Line, 0)},
        {{"the line asks for heating in the first minute after each start",
          {},
          [](const Moment& now, Word& word) {
              if (now.running_ms < kMinuteMs) {
                  set_bits(word, 1, 0);
                  set_flow(word, 80);
              }
          }},
         Rule::MessagesTellTheState,
         restarts},
        {{"hot water at 90 C", {}, [](const Moment&, Word& word) { set_value(word, data_id::kHotWaterSetpoint, 90); }},
         Rule::HotWaterAsWanted,
         hours(1, 250)},
        {{"hot water never enabled", {}, [](const Moment&, Word& word) { set_bits(word, 0, 2); }},
         Rule::HotWaterAsWanted,
         hours(1, 250)},
        {{"a noisy line: hot water stays off after the user has enabled it",  // the same word in every round is no
                                                                              // repeat
          {},
          [](const Moment&, Word& word) { set_bits(word, 0, 2); }},
         Rule::HotWaterAsWanted,
         hours(1, 250).at(0, Knob::HotWater, 0).at(kHourMs / 3, Knob::Line, 3).at(kHourMs / 2, Knob::HotWater, 1)},
        {{"always asks for cooling and a second circuit",
          {},
          [](const Moment&, Word& word) { set_bits(word, 0x14, 0); }},
         Rule::HotWaterAsWanted,
         hours(1, 250)},
        {{"the boiler may not use its burner fully",
          {},
          [](const Moment&, Word& word) { set_value(word, data_id::kMaxModulation, 0); }},
         Rule::ColdRoomGetsHeat,
         hours(1, 250)},
        {{"writes 85 as the highest flow setpoint, then uses 80",
          [](const Moment& now, State& state) {
              if (state.heating && good_room(now)) {
                  heat(state, 80);
              }
          },
          [](const Moment&, Word& word) { set_value(word, data_id::kMaxFlowSetpoint, 85); }},
         Rule::SetpointWithinLimits,
         cold_day(1).at(0, Knob::BoilerMaxC, 60)},
    };
}

std::vector<Planted> faults_in_the_cold() {
    const auto pause_in = [](std::int64_t period_ms, std::int64_t heating_ms) {
        return [period_ms, heating_ms](const Moment& now, State& state) {
            if (now.running_ms % period_ms >= heating_ms) {
                rest(state);
            }
        };
    };
    Scenario long_uptime = cold_day(5);  // the warm radiators go on heating for a while
    long_uptime.counter_start_ms = 0x80000000U - static_cast<std::uint32_t>(kHourMs);
    return {
        {{"a cold room gets water of 20 C",
          [](const Moment&, State& state) {
              if (state.heating) {
                  heat(state, 20);
              }
          },
          {}},
         Rule::ColdRoomGetsHeat,
         cold_day()},
        {{"heats for 2 s in 10 min", pause_in(10 * kMinuteMs, 2 * kSecondMs), {}}, Rule::ColdRoomGetsHeat, cold_day()},
        {{"heating flutters every 2 s", pause_in(4 * kSecondMs, 2 * kSecondMs), {}}, Rule::NoFluttering, cold_day()},
        {{"no heating after 24.9 days",
          [](const Moment& now, State& state) {
              if (now.input.now_ms >= 0x80000000U) {
                  rest(state);
              }
          },
          {}},
         Rule::ColdRoomGetsHeat,
         long_uptime},
        {{"no frost protection",
          [](const Moment& now, State& state) {
              if (now.input.settings.mode == HeatingMode::Off) {
                  rest(state);
              }
          },
          {}},
         Rule::FrostProtection,
         hours(4)
             .at(0, Knob::Algorithm, 3)
             .at(0, Knob::Mode, 0)
             .at(0, Knob::RoomStartC, 3)
             .at(0, Knob::OutsideMeanC, -8)},
        {{"off for good after 3 h",
          [](const Moment& now, State& state) {
              if (now.running_ms > 3 * kHourMs) {
                  rest(state);
              }
          },
          {}},
         Rule::ColdRoomGetsHeat,
         cold_day(8)},
    };
}

std::vector<Planted> faults_in_the_warmth() {
    const auto never_stops = [](std::int64_t period_ms, std::int64_t pause_ms) {
        return [period_ms, pause_ms](const Moment& now, State& state) {
            if (good_room(now)) {
                if (now.running_ms % period_ms < pause_ms) {
                    rest(state);
                } else if (!state.heating) {
                    heat(state, 35);
                }
            }
        };
    };
    const Scenario mild = hours(10).at(0, Knob::RoomStartC, 20).at(0, Knob::TargetC, 18).at(0, Knob::OutsideMeanC, 10);
    return {
        {{"never stops", never_stops(kHourMs, 0), {}}, Rule::WarmRoomStops, mild},
        {{"never stops, but for 2 s in 5 min", never_stops(5 * kMinuteMs, 2 * kSecondMs), {}},
         Rule::WarmRoomStops,
         mild},
        {{"goes on heating for hours after a lower target",
          [](const Moment& now, State& state) {
              if (good_room(now) && now.input.settings.room_setpoint_c < 18.0F && !state.heating) {
                  heat(state, 40);
              }
          },
          {}},
         Rule::WarmRoomStops,
         hours(6)
             .at(0, Knob::RoomStartC, 21)
             .at(0, Knob::TargetC, 22)
             .at(kHourMs, Knob::TargetC, 17)
             .at(0, Knob::OutsideMeanC, 5)},
        {{"Hybrid in mode off heats for 10 min after each start",
          [](const Moment& now, State& state) {
              if (now.running_ms > 5 * kSecondMs && now.running_ms < 10 * kMinuteMs) {
                  heat(state, 60);
              }
          },
          {}},
         Rule::OffNeverHeats,
         hours(2).at(0, Knob::Algorithm, 3).at(0, Knob::Mode, 0).at(kHourMs, Knob::RestartS, 0)},
        {{"goes on for 3 h after the change to mode off",
          [](const Moment& now, State& state) {
              if (now.input.settings.mode == HeatingMode::Off && now.total_ms < 4 * kHourMs) {
                  heat(state, 40);
              }
          },
          {}},
         Rule::OffNeverHeats,
         hours(5).at(kHourMs, Knob::Mode, 0)},
    };
}

/// Review 2: what the thermostat tells the boiler wrongly without the room noticing.
Tampering on_the_line(const std::string& name, std::uint8_t id, const std::function<void(Word&)>& change) {
    return {name, {}, [id, change](const Moment&, Word& word) {
                if (word.id == id) {
                    change(word);
                }
            }};
}

std::vector<Planted> wrong_words() {
    const Scenario day = cold_day(1.5);
    const Rule tells = Rule::MessagesTellTheState;
    const auto as_read = [](std::uint8_t id) {
        return [id](Word& word) { word = {.type = WordType::ReadData, .id = id, .data = 0}; };
    };
    return {
        {on_the_line("ID 57 = the boiler's maximum, but the user wants 45", data_id::kMaxFlowSetpoint,
                     [](Word& word) { word.data = word.type == WordType::WriteData ? bytes(80, 0) : word.data; }),
         Rule::SetpointWithinLimits, Scenario{day}.at(0, Knob::ChMaxC, 45)},
        {on_the_line("ID 24 tells 30 degrees", data_id::kRoomTemperature, [](Word& word) { word.data = f88(30); }),
         tells, day},
        {on_the_line("ID 16 tells 5 degrees", data_id::kRoomSetpoint, [](Word& word) { word.data = f88(5); }), tells,
         day},
        {on_the_line("summer mode while heating", data_id::kStatus,
                     [](Word& word) { word.data = static_cast<std::uint16_t>(word.data | 0x2000); }),
         tells, day},
        {on_the_line("ID 56 is only read", data_id::kHotWaterSetpoint, as_read(data_id::kHotWaterSetpoint)),
         Rule::HotWaterAsWanted, Scenario{day}.at(kHourMs / 2, Knob::HotWaterC, 45)},
        {on_the_line("ID 27 is never asked", data_id::kOutsideTemperature, as_read(data_id::kPressure)),
         Rule::MessagesFlow, Scenario{day}.at(0, Knob::Algorithm, 1).at(0, Knob::OutsideSource, 1)},
    };
}

/// Review 2: Hybrid in a cold house. It may pause there, but not for ever, and not with cool water.
std::vector<Planted> weak_hybrid() {
    const Scenario night = cold_day(12);
    return {
        {{"water of 28 degrees at the most",
          [](const Moment&, State& state) {
              state.flow_setpoint_c = state.heating ? std::min(state.flow_setpoint_c, 28.0F) : state.flow_setpoint_c;
          },
          {}},
         Rule::ColdRoomGetsHeat,
         night},
        {{"heats 75 s in 10 min",
          [](const Moment& now, State& state) {
              if (now.running_ms % (10 * kMinuteMs) >= 75 * kSecondMs) {
                  rest(state);
              }
          },
          {}},
         Rule::ColdRoomGetsHeat,
         night},
        {on_the_line("the burner may not modulate up", data_id::kMaxModulation,
                     [](Word& word) { word = {.type = WordType::WriteData, .id = word.id, .data = bytes(0, 0)}; }),
         Rule::ColdRoomGetsHeat, cold_day(1)},
    };
}

/// Every fault breaks its rule, and the same scenario breaks none without it.
void check(const std::vector<Planted>& all, const MakeThermostat& good) {
    const Scenario* clean = nullptr;
    for (const Planted& planted : all) {
        CAPTURE(planted.fault.name);
        const MakeThermostat faulty = tampered(good, planted.fault);
        if (!breaks_rule(faulty, planted.rule)(planted.scenario)) {  // stops as soon as it does
            FAIL_CHECK("found instead: ", text_of(run(planted.scenario, faulty).violations));
        }
        if (clean == nullptr || !(*clean == planted.scenario)) {
            const RunResult without = run(planted.scenario, good);
            CHECK_MESSAGE(without.violations.empty(), text_of(without.violations), without.last_minutes);
            clean = &planted.scenario;
        }
    }
}

void check(const std::vector<Planted>& all) {
    check(all, tampered(stand_in(), {}));
}

/// The rules know less about Hybrid, which may pause in a cold room. They must still notice the same faults.
void check_with_hybrid(std::vector<Planted> all) {
    for (Planted& planted : all) {
        planted.scenario.at(0, Knob::Algorithm, 3);
    }
    check(all, *controller_by_name("core"));
}

TEST_CASE("a lost integral is caught") {
    check({{{"integral 80 after a restart",
             [](const Moment& now, State& state) {
                 state.integral_c = now.total_ms > 3 * kHourMs ? 80.0F : state.integral_c;
             },
             {}},
            Rule::IntegralKept,
            hours(4).at(3 * kHourMs, Knob::RestartS, 0)}});
}

TEST_CASE("faults on the line are caught") {
    check(faults_on_the_line());
}

TEST_CASE("wrong words that the room does not notice are caught") {
    check(wrong_words());
}

TEST_CASE("a Hybrid that heats too little in a cold house is caught") {
    check_with_hybrid(weak_hybrid());
}

TEST_CASE("faults that leave the room cold are caught") {
    check(faults_in_the_cold());
}

TEST_CASE("faults that heat too much are caught") {
    check(faults_in_the_warmth());
}

TEST_CASE("faults are caught with Hybrid in the real core") {
    check_with_hybrid(faults_in_the_cold());
    check_with_hybrid(faults_in_the_warmth());
}

}  // namespace
}  // namespace ot3::sim
