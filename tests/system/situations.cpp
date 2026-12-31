#include "situations.h"

#include <array>
#include <string_view>
#include <utility>

#include "boiler.h"
#include "calendar.h"
#include "situation_list.h"

namespace ot3::sim {

namespace {

constexpr std::int64_t kMin = kMinuteMs;

constexpr std::array<std::pair<std::string_view, Knob>, 4> kRoomSources{{{"built-in", Knob::BuiltinFault},
                                                                         {"pushed", Knob::PushedFault},
                                                                         {"Bluetooth", Knob::BleFault},
                                                                         {"external", Knob::ExternalFault}}};

void add_normal_days(SituationList& list) {
    list.add("winter day with schedule and showers", list.hours(24)
                                                         .at(0, Knob::OutsideMeanC, -3)
                                                         .at(0, Knob::ScheduleProgram, 1)
                                                         .at(9 * kHourMs, Knob::TapMinutes, 8)
                                                         .at(20 * kHourMs, Knob::TapMinutes, 10));
    for (const BoilerType& type : kBoilerTypes) {
        Scenario scenario = list.hours(8).at(0, Knob::OutsideMeanC, 4).at(3 * kHourMs, Knob::TapMinutes, 8);
        choose_boiler(scenario, type);
        list.add(type.name, scenario);
    }
    list.add("mild day", list.hours(24).at(0, Knob::OutsideMeanC, 14).at(0, Knob::RoomStartC, 22));
    list.add("hold and hot water at the same time", list.hours(4)
                                                        .at(kHourMs, Knob::HoldC, 23)
                                                        .at(kHourMs, Knob::HoldMinutes, 60)
                                                        .at(kHourMs + 5 * kMin, Knob::TapMinutes, 40));
}

void add_room_sensors(SituationList& list) {
    for (std::size_t i = 0; i < kRoomSources.size(); ++i) {
        const auto& [name, fault] = kRoomSources.at(i);
        const Scenario base = list.hours(3).at(0, Knob::RoomSource, static_cast<double>(i));
        for (const int heat : {0, 1}) {
            list.add(std::string{name} + " sensor lost and back" + (heat != 0 ? ", keeps heating" : ""),
                     Scenario{base}.at(0, Knob::HeatOnFailure, heat).at(kHourMs, fault, 1).at(100 * kMin, fault, 0));
        }
        list.add(std::string{name} + " sensor with false values",  // and long enough to be equal again
                 list.hours(4)
                     .at(0, Knob::RoomSource, static_cast<double>(i))
                     .at(30 * kMin, fault, 3)
                     .at(90 * kMin, fault, 0));
        list.add(std::string{name} + " sensor silent from the start",
                 Scenario{base}.at(0, Knob::HeatOnFailure, 1).at(0, fault, 1).at(kHourMs, fault, 0));
        list.add(std::string{name} + " sensor starts with ten minutes of 0.0",  // B62: a real jump follows
                 Scenario{base}.at(0, fault, 4).at(10 * kMin, fault, 0));
        list.add(std::string{"change to a silent sensor: "} + std::string{name},
                 list.hours(2)
                     .at(0, Knob::RoomSource, i == 0 ? 3 : 0)
                     .at(0, fault, 1)
                     .at(30 * kMin, Knob::RoomSource, static_cast<double>(i)));
    }
    list.add("pushed values eight minutes late", list.hours(5)  // B47
                                                     .at(0, Knob::RoomSource, 1)
                                                     .at(0, Knob::OutsideSource, 2)
                                                     .at(kHourMs, Knob::PushedFault, 1)
                                                     .at(kHourMs, Knob::OutsidePushFault, 1)
                                                     .at(68 * kMin, Knob::PushedFault, 0)
                                                     .at(68 * kMin, Knob::OutsidePushFault, 0));
    for (const int factor : {0, 2}) {  // B85
        list.add("room filter with the factor " + std::to_string(factor),
                 list.hours(5).at(kHourMs, Knob::RoomFilter, factor).at(2 * kHourMs, Knob::RoomFilter, 0.00833));
    }
    list.add("pushed values far out of range", list.hours(7)
                                                   .at(0, Knob::RoomSource, 1)
                                                   .at(0, Knob::OutsideSource, 2)
                                                   .at(30 * kMin, Knob::PushedFault, 6)
                                                   .at(30 * kMin, Knob::OutsidePushFault, 6)
                                                   .at(90 * kMin, Knob::PushedFault, 0)
                                                   .at(90 * kMin, Knob::OutsidePushFault, 0)
                                                   .at(3 * kHourMs, Knob::RestartS, 0));  // the original needs it
    list.add("manual mode without a room value",
             list.hours(1).at(0, Knob::Mode, 2).at(0, Knob::BuiltinFault, 1).at(30 * kMin, Knob::BuiltinFault, 0));
}

/// CH min lifts every request, however low (design decision 40). Many units have a stored manual setpoint of 0.
void add_low_requests(SituationList& list) {
    const Scenario base = list.hours(2).at(0, Knob::ChMinC, 40).at(0, Knob::RoomStartC, 18);
    for (const int setpoint_c : {0, 5, 10}) {
        const std::string name = " setpoint " + std::to_string(setpoint_c) + " with CH min";
        list.add("manual" + name, Scenario{base}.at(0, Knob::Mode, 2).at(0, Knob::ManualC, setpoint_c));
        list.add("fail-safe" + name,
                 Scenario{base}
                     .at(0, Knob::HeatOnFailure, 1)
                     .at(0, Knob::FailureC, setpoint_c)
                     .at(0, Knob::RoomSource,
                         1)  // the original notices its silence, unlike that of the built-in sensor (B04)
                     .at(30 * kMin, Knob::PushedFault, 1));
    }
    list.add("curve below 10 with CH min",
             Scenario{base}.at(0, Knob::CurveOffsetC, 40).at(0, Knob::CurveSlope, -2.5).at(0, Knob::OutsideMeanC, 14));
    list.add("manual setpoint 0 without CH min", list.hours(1).at(0, Knob::Mode, 2).at(0, Knob::ManualC, 0));
}

void add_link(SituationList& list) {
    constexpr std::array<std::string_view, 3> kLines{"line cut", "way back cut", "noisy line"};
    for (std::size_t i = 0; i < kLines.size(); ++i) {
        list.add(kLines.at(i),
                 list.hours(2).at(30 * kMin, Knob::Line, static_cast<double>(i + 1)).at(60 * kMin, Knob::Line, 0));
    }
    list.add("STM32 silent", list.hours(2).at(30 * kMin, Knob::Stm32Silent, 1).at(kHourMs, Knob::Stm32Silent, 0));
    list.add("simple and slow boiler", list.hours(4).at(0, Knob::BoilerSimple, 1).at(0, Knob::AnswerMs, 900));
    for (const int answer_ms : {200, 900}) {  // B145: ID 14 is only sent three times after a start
        list.add("STM32 silent soon after the start, answers after " + std::to_string(answer_ms) + " ms",
                 list.hours(3)
                     .at(0, Knob::AnswerMs, answer_ms)
                     .at(kMin, Knob::Stm32Silent, 1)
                     .at(25 * kMin, Knob::Stm32Silent, 0));
    }
    list.add("boiler fault", list.hours(3).at(kHourMs, Knob::BoilerFault, 1).at(2 * kHourMs, Knob::BoilerFault, 0));
}

void add_outside(SituationList& list) {
    // A house that needs heat all the time, so that the setpoint of the curve can always be seen.
    const Scenario cold =
        list.hours(9).at(0, Knob::RoomStartC, 14).at(0, Knob::LossWPerK, 400).at(0, Knob::OutsideMeanC, -8);
    for (const int source : {0, 2, 3, 4}) {
        const std::string name = "outside source " + std::to_string(source);
        const Knob fault =
            source == 0 ? Knob::ExternalFault : (source == 2 ? Knob::OutsidePushFault : Knob::WeatherFault);
        list.add(name + " lost for 5 hours",
                 Scenario{cold}.at(0, Knob::OutsideSource, source).at(kHourMs, fault, 1).at(6 * kHourMs, fault, 0));
        list.add(name + " silent from the start",
                 list.hours(1).at(0, Knob::RoomStartC, 15).at(0, Knob::OutsideSource, source).at(0, fault, 1));
    }
    // The vendor's weather service, which ours does not ask (design decision 65), and then another source.
    list.add("vendor's weather service, after 3 hours the boiler's value",
             Scenario{cold}.at(0, Knob::OutsideSource, 3).at(3 * kHourMs, Knob::OutsideSource, 1));
    list.add("vendor's weather service, no value from the boiler, after 3 hours a pushed value",
             Scenario{cold}
                 .at(0, Knob::OutsideSource, 3)
                 .at(kHourMs, Knob::BoilerOutside, 2)
                 .at(3 * kHourMs, Knob::OutsideSource, 2));
    list.add("boiler always reports 0.0 outside", list.hours(2).at(0, Knob::BoilerOutside, 1));
    list.add("boiler loses its outside sensor",
             list.hours(5).at(kHourMs, Knob::BoilerOutside, 2).at(2 * kHourMs, Knob::BoilerOutside, 0));
    list.add("boiler no longer knows ID 27", list.hours(3).at(kHourMs, Knob::BoilerOutside, 3));
    // Design decision 1: only a lost value of the boiler itself is bridged, and only until a restart.
    list.add("boiler without its outside sensor for 6 hours, a restart after 5",
             Scenario{cold}
                 .at(kHourMs, Knob::BoilerOutside, 2)
                 .at(6 * kHourMs, Knob::RestartS, 5)
                 .at(7 * kHourMs, Knob::BoilerOutside, 0));
    list.add("boiler does not know ID 27 for 8 hours", Scenario{cold}.at(kHourMs, Knob::BoilerOutside, 3));
    list.add("a pushed value outside, then a boiler that has none", Scenario{cold}
                                                                        .at(0, Knob::OutsideSource, 2)
                                                                        .at(0, Knob::BoilerOutside, 1)
                                                                        .at(2 * kHourMs, Knob::OutsideSource, 1));
    const Scenario steady = list.hours(5).at(0, Knob::OutsideSwingK, 0).at(0, Knob::OutsideDriftK, 0);
    list.add("steady outside temperature", steady);
    list.add("exactly 0.0 outside, and a restart", Scenario{steady}
                                                       .at(0, Knob::OutsideMeanC, 2)
                                                       .at(kHourMs, Knob::OutsideMeanC, 0)
                                                       .at(2 * kHourMs, Knob::RestartS, 0));
}

void add_restarts_and_clock(SituationList& list) {
    list.add("restart, then a power cut",
             list.hours(3).at(kHourMs, Knob::RestartS, 0).at(2 * kHourMs, Knob::PowerCutS, 600));
    list.add("restart without network", list.hours(2)
                                            .at(0, Knob::RoomSource, 1)
                                            .at(30 * kMin, Knob::Network, 0)
                                            .at(31 * kMin, Knob::RestartS, 0)
                                            .at(80 * kMin, Knob::Network, 1));
    list.add("two hours without network, and a restart in them",  // B155
             list.hours(10)
                 .at(0, Knob::OutsideMeanC, -5)
                 .at(2 * kHourMs, Knob::Network, 0)
                 .at(3 * kHourMs, Knob::RestartS, 0)
                 .at(4 * kHourMs, Knob::Network, 1));
    list.add("network lost and back, then a restart",  // B155
             list.hours(10)
                 .at(0, Knob::OutsideMeanC, -5)
                 .at(2 * kHourMs, Knob::Network, 0)
                 .at(4 * kHourMs, Knob::Network, 1)
                 .at(4 * kHourMs + kMin, Knob::RestartS, 0));
    list.add("clock jumps with a schedule", list.hours(5)
                                                .at(0, Knob::ScheduleProgram, 1)
                                                .at(kHourMs, Knob::ClockErrorS, 28800)
                                                .at(3 * kHourMs, Knob::ClockErrorS, -7200));
    for (const auto& [name, start] : {std::pair{"summer time begins", utc_midnight(2027, 3, 27)},
                                      std::pair{"summer time ends", utc_midnight(2027, 10, 30)}}) {
        constexpr std::int64_t kEveningS = 21 * 3600;
        Scenario scenario = list.hours(12).at(0, Knob::ScheduleProgram, 1);
        scenario.start_unix_s = start + kEveningS;
        list.add(name, scenario);
    }
}

void add_people(SituationList& list) {
    Scenario modes = list.hours(6).at(0, Knob::HeatOnFailure, 1);
    int hour = 1;
    for (const int mode : {0, 2, 3, 0, 1}) {
        modes.at(hour * kHourMs, Knob::Mode, mode);
        ++hour;
    }
    list.add("all modes one after the other", modes);
    list.add("all modes with a failed sensor", Scenario{modes}.at(30 * kMin, Knob::BuiltinFault, 1));
    list.add("heating switched off with a failed sensor",  // B02
             list.hours(8)
                 .at(0, Knob::RoomSource, 1)
                 .at(0, Knob::HeatOnFailure, 1)
                 .at(kHourMs, Knob::PushedFault, 1)
                 .at(2 * kHourMs, Knob::Mode, 0)
                 .at(4 * kHourMs, Knob::Mode, 1)
                 .at(5 * kHourMs, Knob::PushedFault, 0));
    list.add("hot water switched off and on",  // B18
             list.hours(5).at(kHourMs, Knob::HotWater, 0).at(3 * kHourMs, Knob::HotWater, 1));
    list.add("changing limits", list.hours(8)
                                    .at(kHourMs, Knob::ChMaxC, 45)
                                    .at(2 * kHourMs, Knob::ChMinC, 50)
                                    .at(3 * kHourMs, Knob::ChMaxC, 10)
                                    .at(4 * kHourMs, Knob::ChMinC, 0)
                                    .at(5 * kHourMs, Knob::ChMaxC, 0));
    list.add("changing PID floor", list.hours(6)
                                       .at(0, Knob::PidFloorC, 37)
                                       .at(kHourMs, Knob::PidFloorC, 50)
                                       .at(2 * kHourMs, Knob::ChMinC, 45)
                                       .at(3 * kHourMs, Knob::PidFloorC, 40)
                                       .at(4 * kHourMs, Knob::ChMaxC, 42)
                                       .at(5 * kHourMs, Knob::PidFloorC, 0));
    list.add("PID floor above the highest setpoint",
             list.hours(3).at(0, Knob::PidFloorC, 60).at(0, Knob::ChMaxC, 50).at(0, Knob::RoomStartC, 17));
    Scenario algorithms = list.hours(5);
    for (const int step : {1, 2, 3, 4}) {
        algorithms.at(step * kHourMs, Knob::Algorithm, step % 4);
    }
    list.add("changing algorithms", algorithms);
    list.add("setpoint up and down", list.hours(6)
                                         .at(kHourMs, Knob::TargetC, 16)
                                         .at(3 * kHourMs, Knob::TargetC, 22)
                                         .at(5 * kHourMs, Knob::Window, 1));
    list.add("highest setpoint below the lowest of the boiler",
             list.hours(2).at(0, Knob::ChMaxC, 30).at(0, Knob::ChMinC, 35));
}

}  // namespace

std::vector<Situation> situations(Algorithm algorithm, int tick_ms) {
    SituationList list{algorithm, tick_ms};
    add_normal_days(list);
    add_room_sensors(list);
    add_low_requests(list);
    add_link(list);
    add_outside(list);
    add_restarts_and_clock(list);
    add_people(list);
    add_boost(list);
    add_hot_water_range(list);
    add_missed_boost(list);
    add_rare_moments(list);
    if (algorithm == Algorithm::Hybrid) {
        add_hybrid(list);
    }
    return list.take();
}

std::vector<Situation> wrap_sweep(int count) {
    constexpr std::uint32_t kFirstMs = 60'000;
    constexpr std::uint32_t kStepMs = 100;
    constexpr int kTickMs = 100;
    std::vector<Situation> list;
    for (int i = 0; i < count; ++i) {
        const std::uint32_t before_ms = kFirstMs + static_cast<std::uint32_t>(i) * kStepMs;
        Scenario scenario = SituationList{Algorithm::Pid, kTickMs}.hours(0.05);
        scenario.counter_start_ms = 0U - before_ms;
        list.push_back({"counter wraps after " + std::to_string(before_ms) + " ms", scenario});
    }
    return list;
}

std::vector<Situation> long_situations() {
    constexpr int kTickMs = 1000;
    SituationList list{Algorithm::Pid, kTickMs};
    const Scenario days = list.hours(60 * 24);
    list.add("60 days: weekly boost, switched off after 8 days", Scenario{days}
                                                                     .at(0, Knob::BoilerTank, 1)
                                                                     .at(0, Knob::HotWaterC, 45)
                                                                     .at(0, Knob::Legionella, 1)
                                                                     .at(8 * kDayMs, Knob::Legionella, 0));
    list.add("60 days: restart without network after 30, with network after 40",
             Scenario{days}
                 .at(29 * kDayMs, Knob::Network, 0)
                 .at(30 * kDayMs, Knob::RestartS, 0)
                 .at(31 * kDayMs, Knob::Network, 1)
                 .at(40 * kDayMs, Knob::RestartS, 0));
    list.add("60 days: line cut after an hour, for 55 days",
             Scenario{days}.at(kHourMs, Knob::Line, 1).at(55 * kDayMs, Knob::Line, 0));
    list.add("60 days: pushed values stop for 55 days",  // B64
             Scenario{days}
                 .at(0, Knob::RoomSource, 1)
                 .at(kHourMs, Knob::PushedFault, 1)
                 .at(55 * kDayMs, Knob::PushedFault, 0));
    list.add("60 days: built-in sensor chosen after 30",  // B05
             Scenario{days}.at(0, Knob::RoomSource, 1).at(30 * kDayMs, Knob::RoomSource, 0));
    SituationList hybrid{Algorithm::Hybrid, kTickMs};
    hybrid.add("26 days: restart after 25", hybrid.hours(26 * 24).at(25 * kDayMs, Knob::RestartS, 0));  // B15
    std::vector<Situation> all = list.take();
    all.push_back(hybrid.take().front());
    return all;
}

std::vector<Situation> with_events(std::vector<Situation> list, const std::vector<Event>& at_start) {
    for (Situation& situation : list) {
        for (const Event& event : at_start) {
            situation.scenario.at(event.at_ms, event.knob, event.value);
        }
    }
    return list;
}

}  // namespace ot3::sim
