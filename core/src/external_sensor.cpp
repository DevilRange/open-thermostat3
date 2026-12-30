#include "ot3/external_sensor.h"

#include <cmath>

namespace ot3::control {

void ExternalSensor::report(std::uint32_t now_ms, float temperature_c) {
    if (deviations_.power_on_value_dropped && is_power_on_value(temperature_c)) {
        return;
    }
    if (!contains(kExternalRange, temperature_c)) {
        state_ = State::Implausible;
        return;
    }
    const bool jump = deviations_.fault_settings_work && is_jump(temperature_c);
    last_report_c_ = temperature_c;
    freshness_.value_arrived(now_ms);
    if (jump) {
        count_jump();
        return;
    }
    jumps_ = 0;
    last_accepted_c_ = temperature_c;
    value_c_ = temperature_c + offset_k_;
    has_value_ = true;
    state_ = State::Good;
}

bool ExternalSensor::is_power_on_value(float temperature_c) const {
    constexpr float kPowerOnC = 85.0F;  // what a DS18B20 holds before its first conversion
    constexpr float kNearbyC = 80.0F;
    const bool near_last = has_value_ && last_accepted_c_ >= kNearbyC;
    return temperature_c == kPowerOnC && !near_last;
}

bool ExternalSensor::is_jump(float temperature_c) const {
    // Nothing to compare with at the start, after a report that was not plausible and after a long silence.
    const bool has_reference = (state_ == State::Good || state_ == State::Jumping) && freshness_.fresh();
    const bool checked = rules_.largest_change_k > 0.0F;
    return checked && has_reference && std::fabs(temperature_c - last_report_c_) > rules_.largest_change_k;
}

void ExternalSensor::count_jump() {
    if (jumps_ >= rules_.tolerated_count) {
        state_ = State::Jumping;
    } else {
        ++jumps_;
    }
}

SensorReading ExternalSensor::reading() const {
    const bool bad = state_ == State::Implausible || state_ == State::Jumping;
    if (bad || (deviations_.silent_sensor_fails && freshness_.expired())) {
        return {.ready = true, .good = false, .value_c = value_c_};
    }
    const bool good = state_ == State::Good && (freshness_.fresh() || !deviations_.silent_sensor_fails);
    return {.ready = good, .good = good, .value_c = value_c_};
}

}  // namespace ot3::control
