#include "ot3/sensor_fallback.h"

#include <optional>

#include "ot3/elapsed.h"
#include "ot3/fallback_limits.h"

namespace ot3::control {

SensorReading SensorFallback::step(std::uint32_t now_ms, const Input& input) {
    if (input.sensor.source == RoomSource::Builtin) {
        stop();
        return input.chosen;
    }
    follow(input.sensor);
    const bool has_failed = input.chosen.ready && !input.chosen.good;
    const bool is_back = chosen_is_back(now_ms, input.chosen.good);
    is_on_trial_ = has_failed || (is_on_trial_ && !is_back);
    learn(now_ms, input);
    if (!input.enabled) {
        stop();
        return input.chosen;
    }
    if (state_.active && (is_back || !input.builtin.good)) {
        stop();
    }
    if (!state_.active && has_failed && input.builtin.good) {
        state_.active = true;
        minute_ms_ = now_ms;
    }
    if (!state_.active) {
        return input.chosen;
    }
    count_minutes(now_ms);
    const std::optional<float> learned_k = difference_.learned_k();
    state_.is_corrected = learned_k.has_value();
    const float correction_k = learned_k.value_or(input.manual_offset_k);
    return {.ready = true, .good = true, .value_c = input.builtin.value_c + correction_k};
}

/// A sensor that is not back yet may say anything. It teaches only as long as nothing is known: with a weak radio it
/// may never be back for 5 minutes, and without a correction the room would stay too cold.
void SensorFallback::learn(std::uint32_t now_ms, const Input& input) {
    const bool may_teach = !is_on_trial_ || !difference_.learned_k().has_value();
    if (may_teach && input.chosen.good && input.builtin.good) {
        difference_.observe(now_ms, input.chosen.value_c - input.builtin.value_c);
    }
}

void SensorFallback::follow(const RoomSensor& sensor) {
    if (sensor != sensor_) {
        sensor_ = sensor;
        is_on_trial_ = false;
        stop();
    }
    difference_.choose(sensor);
}

bool SensorFallback::chosen_is_back(std::uint32_t now_ms, bool is_good) {
    if (is_good && !was_good_) {
        good_since_ms_ = now_ms;
    }
    was_good_ = is_good;
    return is_good && has_elapsed(now_ms, good_since_ms_, fallback::kSensorIsBackMs);
}

void SensorFallback::count_minutes(std::uint32_t now_ms) {
    if (has_elapsed(now_ms, minute_ms_, fallback::kMinuteMs)) {
        minute_ms_ += fallback::kMinuteMs;
        ++state_.minutes;
    }
}

}  // namespace ot3::control
