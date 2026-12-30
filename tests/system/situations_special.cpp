#include <array>
#include <string>
#include <string_view>

#include "calendar.h"
#include "situation_list.h"

namespace ot3::sim {

namespace {

constexpr std::int64_t kMin = kMinuteMs;

}  // namespace

/// What the fixes of Hybrid are about (B70 to B74, B139).
void add_hybrid(SituationList& list) {
    const Scenario cold = list.hours(12).at(0, Knob::OutsideMeanC, -3);
    Scenario taps = cold;
    Scenario short_taps = cold;
    for (int i = 0; i < 20; ++i) {  // every 25 minutes, so that some of them meet the first minutes of a burn
        const std::int64_t at_ms = kHourMs + i * 25 * kMinuteMs;
        taps.at(at_ms, Knob::TapMinutes, 8);
        short_taps.at(at_ms, Knob::TapMinutes, 1);
    }
    list.add("hot water many times in a cold house", taps);
    list.add("a little hot water many times on a mild day", short_taps.at(0, Knob::OutsideMeanC, 8));
    Scenario nights = list.hours(48).at(0, Knob::OutsideMeanC, 0);
    for (int day = 0; day < 2; ++day) {
        nights.at(day * kDayMs + 10 * kHourMs, Knob::TargetC, 17).at(day * kDayMs + 18 * kHourMs, Knob::TargetC, 21);
    }
    list.add("two nights 4 K lower", nights);
    list.add("target 4 K higher in one step", list.hours(16)
                                                  .at(0, Knob::OutsideMeanC, 0)
                                                  .at(0, Knob::RoomStartC, 17)
                                                  .at(0, Knob::TargetC, 17)
                                                  .at(3 * kHourMs, Knob::TargetC, 21));
    list.add("house that cannot get warm", list.hours(30)
                                               .at(0, Knob::RoomStartC, 15)
                                               .at(0, Knob::OutsideMeanC, -8)
                                               .at(0, Knob::TargetC, 23)
                                               .at(0, Knob::LossWPerK, 300));
    list.add("outside temperature lost for 8 hours, with hot water", Scenario{taps}
                                                                         .at(0, Knob::OutsideSource, 2)
                                                                         .at(2 * kHourMs, Knob::OutsidePushFault, 1)
                                                                         .at(10 * kHourMs, Knob::OutsidePushFault, 0));
    list.add("boiler without an outside sensor, with hot water", Scenario{taps}
                                                                     .at(0, Knob::OutsideSource, 1)
                                                                     .at(0, Knob::BoilerOutside, 3)
                                                                     .at(8 * kHourMs, Knob::OutsideSource, 2));
    list.add("cold house that gets warm later", list.hours(40)
                                                    .at(0, Knob::RoomStartC, 15)
                                                    .at(0, Knob::OutsideMeanC, -8)
                                                    .at(0, Knob::TargetC, 22)
                                                    .at(0, Knob::LossWPerK, 220)
                                                    .at(12 * kHourMs, Knob::OutsideMeanC, 6));
    Scenario first_burns = list.hours(24).at(0, Knob::OutsideMeanC, 2).at(0, Knob::TargetC, 15);
    for (int i = 0; i < 4; ++i) {  // hot water comes 1.5 minutes after the target has been raised, so in a new burn
        const std::int64_t at_ms = kHourMs + i * 6 * kHourMs;
        first_burns.at(at_ms, Knob::TargetC, 21).at(at_ms + 90 * kSecondMs, Knob::TapMinutes, 5 + i);
        first_burns.at(at_ms + 3 * kHourMs, Knob::TargetC, 15);
    }
    list.add("hot water in the first minutes of a burn", first_burns);
    list.add("window open for 20 minutes",
             Scenario{cold}.at(3 * kHourMs, Knob::Window, 1).at(3 * kHourMs + 20 * kMinuteMs, Knob::Window, 0));
    list.add("other room sensor while heating",
             Scenario{cold}.at(2 * kHourMs, Knob::RoomSource, 1).at(6 * kHourMs, Knob::RoomSource, 0));
    list.add(
        "heating off for the night",
        list.hours(20).at(0, Knob::OutsideMeanC, 4).at(8 * kHourMs, Knob::Mode, 0).at(14 * kHourMs, Knob::Mode, 1));
}

/// The weekly boost to 60 C from 02:00 to 03:00, before and after the 128th day of the year (B08), with the user's own
/// setpoint below and above it (B82).
void add_boost(SituationList& list) {
    struct Night {
        std::string_view name;
        std::int64_t start_unix_s;  // 01:30 local time
        int weekday;
    };
    constexpr std::int64_t kHourS = 3600;
    const std::array<Night, 2> nights{{{"winter", utc_midnight(2027, 1, 15) - kHourS / 2, 5},
                                       {"summer", utc_midnight(2027, 6, 1) - 3 * kHourS / 2, 2}}};
    for (const Night& night : nights) {
        for (const int own_c : {45, 65}) {
            Scenario scenario = list.hours(7);
            scenario.start_unix_s = night.start_unix_s;
            list.add("weekly boost in " + std::string{night.name} + ", own setpoint " + std::to_string(own_c),
                     scenario.at(0, Knob::BoilerTank, 1)
                         .at(0, Knob::Legionella, 1)
                         .at(0, Knob::LegionellaWeekday, night.weekday)
                         .at(0, Knob::HotWaterC, own_c));
        }
    }
}

/// The hot-water setpoint outside of the range that the boiler tells with ID 48 (B146), and ranges that say nothing.
void add_hot_water_range(SituationList& list) {
    const Scenario boost =
        Scenario{list.hours(6)}.at(0, Knob::BoilerTank, 1).at(0, Knob::Legionella, 1).at(0, Knob::LegionellaWeekday, 5);
    struct Case {
        std::string_view name;
        int own_c;
        int lowest_c;
        int highest_c;
    };
    constexpr std::array<Case, 5> kCases{{{"own setpoint above the boiler's range", 65, 35, 55},
                                          {"own setpoint below the boiler's range", 30, 40, 60},
                                          {"weekly boost above the boiler's range", 45, 35, 55},
                                          {"hot-water range 0 to 0", 45, 0, 0},
                                          {"hot-water range 255 to 255", 45, 255, 255}}};
    for (const Case& one : kCases) {
        Scenario scenario = boost;
        scenario.start_unix_s = utc_midnight(2027, 1, 15) - 1800;  // 01:30 local time
        list.add(one.name, scenario.at(0, Knob::HotWaterC, one.own_c)
                               .at(0, Knob::BoilerHotLowestC, one.lowest_c)
                               .at(0, Knob::BoilerHotHighestC, one.highest_c)
                               .at(9 * kHourMs / 2, Knob::HotWaterC, 50));  // inside, after the boost
    }
}

/// The boiler is away in the hour of the weekly boost (B147): only at its beginning, or for the whole hour, so that it
/// is made up the next night.
void add_missed_boost(SituationList& list) {
    const auto away = [&list](double duration_h, std::int64_t until_ms) {
        Scenario scenario = list.hours(duration_h);
        scenario.start_unix_s = utc_midnight(2027, 1, 15) - 1800;
        return scenario.at(0, Knob::BoilerTank, 1)
            .at(0, Knob::HotWaterC, 45)
            .at(0, Knob::Legionella, 1)
            .at(0, Knob::LegionellaWeekday, 5)
            .at(10 * kMin, Knob::Line, 1)
            .at(until_ms, Knob::Line, 0);
    };
    list.add("boiler away at the beginning of the weekly boost", away(5, 50 * kMin));
    list.add("boiler away for the whole hour of the weekly boost", away(30, 2 * kHourMs));
}

void add_rare_moments(SituationList& list) {
    // With this tick, seed and start one value arrives exactly then.
    constexpr std::int64_t kArrivesMs = kHourMs + 2 * kSecondMs;
    Scenario at_zero = list.hours(5).at(0, Knob::TickMs, 1000).at(0, Knob::RoomSource, 1).at(0, Knob::PushPeriodS, 60);
    at_zero.counter_start_ms = 0U - static_cast<std::uint32_t>(kArrivesMs);
    list.add("pushed value at the moment when the counter is 0", at_zero);
    // The call for heat stays in the original until Hybrid runs again without heating (01, H5).
    list.add("Hybrid heats against frost, then another algorithm",
             list.hours(9)
                 .at(0, Knob::Algorithm, 3)
                 .at(0, Knob::Mode, 0)
                 .at(0, Knob::RoomStartC, 4)
                 .at(0, Knob::OutsideMeanC, -8)
                 .at(0, Knob::ChMinC, 35)
                 .at(kHourMs, Knob::Algorithm, list.algorithm())
                 .at(2 * kHourMs, Knob::ChMinC, 0)
                 .at(2 * kHourMs, Knob::Mode, 1)
                 .at(4 * kHourMs, Knob::Algorithm, 3)
                 .at(4 * kHourMs, Knob::Mode, 0)
                 .at(250 * kMin, Knob::Algorithm, list.algorithm())
                 .at(250 * kMin, Knob::Mode, 1));
    // In 1 of 100 phases the original does not read the built-in sensor any more until a restart (01, H20).
    Scenario wraps = list.hours(7).at(0, Knob::TickMs, 100).at(3 * kHourMs, Knob::RestartS, 0);
    wraps.counter_start_ms = 0U - static_cast<std::uint32_t>(kHourMs + 600);
    list.add("counter wraps after an hour, later a restart", wraps);
    // The boiler of the original keeps the 45 until another limit is written.
    list.add("CH max 45 removed, later 60", list.hours(9)
                                                .at(0, Knob::OutsideMeanC, -3)
                                                .at(0, Knob::ChMaxC, 45)
                                                .at(2 * kHourMs, Knob::ChMaxC, 0)
                                                .at(4 * kHourMs, Knob::ChMaxC, 60));
    // The integral is at its limit and does not change for so long that its last message is too old.
    list.add(
        "house that cannot get warm, restart after 16 hours",
        list.hours(21).at(0, Knob::OutsideMeanC, -8).at(0, Knob::LossWPerK, 450).at(16 * kHourMs, Knob::RestartS, 0));
    list.add("CH min 35 with an hour off, later without", list.hours(8)
                                                              .at(0, Knob::OutsideMeanC, 2)
                                                              .at(0, Knob::ChMinC, 35)
                                                              .at(kHourMs, Knob::Mode, 0)
                                                              .at(2 * kHourMs, Knob::Mode, 1)
                                                              .at(3 * kHourMs, Knob::ChMinC, 0));
}

}  // namespace ot3::sim
