// Faults that break a rule together with another finding of the same rule. Here the finding itself has to be there, so
// that each check of the rules is needed.
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "campaign.h"
#include "controllers.h"
#include "simulation.h"
#include "tampered.h"

namespace ot3::sim {
namespace {

struct Finding {
    std::string_view text;
    Tampering fault;
};

Tampering on_the_line(std::uint8_t id, const std::function<void(Word&)>& change) {
    return {.name = {}, .state = {}, .word = [id, change](const Moment& /*now*/, Word& word) {
                if (word.id == id) {
                    change(word);
                }
            }};
}

Scenario cold_room(double hours, int tick_ms) {
    Scenario scenario;
    scenario.start_unix_s = 1799918400;  // 14 January 2027, 10:20 local time
    scenario.duration_ms = static_cast<std::int64_t>(hours * static_cast<double>(kHourMs));
    return scenario.at(0, Knob::TickMs, tick_ms).at(0, Knob::RoomStartC, 15).at(0, Knob::OutsideMeanC, -3);
}

void check(const Scenario& scenario, const MakeThermostat& good, const std::vector<Finding>& all) {
    for (const Finding& one : all) {
        CAPTURE(one.text);
        const RunResult with = run(scenario, tampered(good, one.fault));
        const bool found = std::ranges::any_of(
            with.violations, [&one](const Violation& each) { return each.text.find(one.text) != std::string::npos; });
        CHECK_MESSAGE(found, "found instead: ", text_of(with.violations));
    }
    const RunResult without = run(scenario, good);
    CHECK_MESSAGE(without.violations.empty(), text_of(without.violations));
}

TEST_CASE("each finding about the words is needed") {
    constexpr float kWarmerK = 3.0F;
    const Scenario fixed_setpoint = cold_room(0.5, 1000).at(0, Knob::Mode, 2).at(0, Knob::HotWaterC, 55);
    check(fixed_setpoint, stand_in(),
          {{"ID 0 or ID 1 missing",
            on_the_line(data_id::kFlowSetpoint,
                        [](Word& word) { word = {.type = WordType::ReadData, .id = data_id::kPressure, .data = 0}; })},
           {"ID 56 = 45 is not the user's setting",
            on_the_line(data_id::kHotWaterSetpoint,
                        [](Word& word) { word.data = word.type == WordType::WriteData ? f88(45) : word.data; })},
           {"no valid request",
            on_the_line(data_id::kRoomTemperature, [](Word& word) { word.type = WordType::ReadAck; })},
           {"setpoint differs from the state",
            on_the_line(data_id::kFlowSetpoint, [](Word& word) { word.data = f88(33); })},
           {"expected, but heating 1",
            {.name = {},
             .state = [](const Moment& /*now*/,
                         ThermostatState& state) { state.flow_setpoint_c += state.heating ? kWarmerK : 0.0F; },
             .word = {}}}});
}

/// It heats less than half of the time, but not so little that any pulsing would explain it.
TEST_CASE("Hybrid may not pause for long in a cold room, or see an open window for ever") {
    const Tampering pauses{.name = {},
                           .state =
                               [](const Moment& now, ThermostatState& state) {
                                   if (now.running_ms % (10 * kMinuteMs) >= 4 * kMinuteMs) {
                                       state.heating = false;
                                       state.flow_setpoint_c = static_cast<float>(kIdleFlowC);
                                   }
                               },
                           .word = {}};
    const Tampering window{.name = {},
                           .state = [](const Moment& /*now*/, ThermostatState& state) { state.window_open = true; },
                           .word = {}};
    check(cold_room(5, 1000).at(0, Knob::Algorithm, 3), *controller_by_name("core"),
          {{"room 1", pauses}, {"open window assumed for more than 30 min", window}});
}

TEST_CASE("a link that answers again may not count as lost for ever") {
    const Tampering lost{.name = {},
                         .state =
                             [was_lost = false](const Moment& /*now*/, ThermostatState& state) mutable {
                                 was_lost = was_lost || state.link_lost;
                                 state.link_lost = was_lost;
                             },
                         .word = {}};
    const Scenario gap = cold_room(0.5, 1000).at(5 * kMinuteMs, Knob::Line, 1).at(10 * kMinuteMs, Knob::Line, 0);
    check(gap, stand_in(), {{"s, but counts as lost", lost}});
}

TEST_CASE("the weekly boost ends on the boiler, too") {
    const Tampering stays{.name = {}, .state = {}, .word = [hot = false](const Moment& /*now*/, Word& word) mutable {
                              constexpr double kBoostC = 60.0;
                              if (word.id == data_id::kHotWaterSetpoint && word.type == WordType::WriteData) {
                                  hot = hot || from_f88(word.data) == kBoostC;
                                  word.data = hot ? f88(kBoostC) : word.data;
                              }
                          }};
    Scenario night = cold_room(3, 1000).at(0, Knob::BoilerTank, 1).at(0, Knob::HotWaterC, 45);
    night.start_unix_s = 1799973000;  // 15 January 2027, 01:30 local time
    check(night.at(0, Knob::Legionella, 1).at(0, Knob::LegionellaWeekday, 5), *controller_by_name("core"),
          {{"min after a boost began", stays}});
}

}  // namespace
}  // namespace ot3::sim
