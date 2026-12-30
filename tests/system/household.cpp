#include "household.h"

#include <array>

namespace ot3::sim {

namespace {

constexpr int kMinutesPerHour = 60;

struct SchedulePoint {
    int minute = 0;
    double setpoint_c = 0.0;
};

using Day = std::array<SchedulePoint, 4>;
constexpr Day kWorkday{{{6 * kMinutesPerHour + 30, 21.0},
                        {8 * kMinutesPerHour + 30, 18.0},
                        {16 * kMinutesPerHour, 21.5},
                        {22 * kMinutesPerHour + 30, 17.0}}};
constexpr Day kWeekend{{{8 * kMinutesPerHour, 21.0},
                        {13 * kMinutesPerHour, 20.5},
                        {18 * kMinutesPerHour, 21.5},
                        {23 * kMinutesPerHour + 30, 17.0}}};

double value_in_force(int program, const WallClock& clock) {
    const bool is_weekend = clock.weekday == 0 || clock.weekday == 6;
    const Day& day = program == 1 && !is_weekend ? kWorkday : kWeekend;
    double setpoint_c = day.back().setpoint_c;  // before the first point the last one of the day before still holds
    for (const SchedulePoint& point : day) {
        if (clock.hour * kMinutesPerHour + clock.minute >= point.minute) {
            setpoint_c = point.setpoint_c;
        }
    }
    return setpoint_c;
}

}  // namespace

void Household::take(const Event& event, const Knobs& knobs) {
    if (event.knob == Knob::TargetC) {
        setpoint_c_ = event.value;
    }
    if (event.knob == Knob::HoldMinutes) {
        hold_until_ms_ = event.at_ms + static_cast<std::int64_t>(knobs[Knob::HoldMinutes]) * kMinuteMs;
    }
}

double Household::setpoint(std::int64_t now_ms, const WallClock& clock, const Knobs& knobs) {
    const int program = knobs.number(Knob::ScheduleProgram);
    if (program != 0 && clock.valid) {
        const double point_c = value_in_force(program, clock);
        if (program != program_ || point_c != last_point_c_) {  // a new point; until then the dial counts
            setpoint_c_ = point_c;
            last_point_c_ = point_c;
        }
        program_ = program;
    } else if (program == 0) {
        program_ = 0;
    }
    return now_ms < hold_until_ms_ ? knobs[Knob::HoldC] : setpoint_c_;
}

}  // namespace ot3::sim
