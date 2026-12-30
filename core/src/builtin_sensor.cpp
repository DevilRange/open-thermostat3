#include "ot3/builtin_sensor.h"

#include "ot3/elapsed.h"

namespace ot3::control {

namespace {

constexpr float kRawSteps = 1048576.0F;  // 2^20

}  // namespace

float builtin_temperature(std::uint32_t temperature_raw) {
    constexpr float kSpanC = 200.0F;
    constexpr float kLowestC = -50.0F;
    return (static_cast<float>(temperature_raw) / kRawSteps * kSpanC) + kLowestC;
}

std::uint8_t builtin_humidity(std::uint32_t humidity_raw) {
    constexpr float kPercent = 100.0F;
    return static_cast<std::uint8_t>(static_cast<float>(humidity_raw) / kRawSteps * kPercent);
}

void BuiltinSensor::poll(std::uint32_t now_ms, BuiltinSensorPort& port) {
    if (!poll_is_due(now_ms)) {
        return;
    }
    last_poll_ms_ = now_ms;
    polled_ = true;
    if (!contacted_) {
        contacted_ = port.initialise();
        if (contacted_) {
            start_measurement(port);
        }
        return;
    }
    if (!measuring_) {
        start_measurement(port);
        return;
    }
    const RawMeasurement measurement = port.read_measurement();
    measuring_ = measurement.status == RawMeasurement::Status::Busy;
    if (measurement.status == RawMeasurement::Status::Done) {
        take(measurement, now_ms);
    }
}

void BuiltinSensor::start_measurement(BuiltinSensorPort& port) {
    // As in the original, a failed start is not noticed: the next poll reads whatever comes (05-sensors.json, "sensor
    // dies").
    (void)port.start_measurement();
    measuring_ = true;
}

bool BuiltinSensor::poll_is_due(std::uint32_t now_ms) const {
    constexpr std::uint32_t kPollMs = 5000;
    if (!polled_) {
        return true;
    }
    if (deviations_.builtin_poll_by_elapsed_time) {
        return elapsed_ms(now_ms, last_poll_ms_) > kPollMs;
    }
    const std::uint32_t due_ms = last_poll_ms_ + kPollMs;
    return now_ms > due_ms;  // as the original: never true again if the counter wraps before the poll (H20)
}

void BuiltinSensor::correct_present_value() {
    if (has_value_) {
        value_c_ = measured_c_ + offset_k_;
    }
}

void BuiltinSensor::take(const RawMeasurement& measurement, std::uint32_t now_ms) {
    const float temperature_c = builtin_temperature(measurement.temperature_raw);
    if (!contains(kBuiltinRange, temperature_c)) {
        return;
    }
    measured_c_ = temperature_c;
    value_c_ = temperature_c + offset_k_;
    humidity_percent_ = builtin_humidity(measurement.humidity_raw);
    has_value_ = true;
    freshness_.value_arrived(now_ms);
}

SensorReading BuiltinSensor::reading() const {
    if (deviations_.silent_sensor_fails && freshness_.expired()) {
        return {.ready = true, .good = false, .value_c = value_c_};
    }
    if (deviations_.silent_sensor_fails && has_value_ && !freshness_.fresh()) {
        return {.ready = false, .good = false, .value_c = value_c_};  // chosen again, only an old value so far
    }
    // The original is ready from the first contact on, about 5 s before there is a value (H3).
    const bool ready = deviations_.builtin_needs_reading ? has_value_ : contacted_;
    return {.ready = ready, .good = ready, .value_c = value_c_};
}

}  // namespace ot3::control
