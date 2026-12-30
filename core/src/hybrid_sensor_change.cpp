#include "ot3/hybrid_sensor_change.h"

#include "ot3/elapsed.h"

namespace ot3::hybrid {

bool SensorChange::step(std::uint32_t now_ms, RoomSensorNumber sensor) {
    constexpr std::uint32_t kPauseMs = 300'000;  // spec 04, H2 `WINDOW_PAUSE`
    if (sensor_.has_value() && *sensor_ != sensor) {
        is_new_ = true;
        changed_ms_ = now_ms;
    } else if (is_new_ && has_elapsed(now_ms, changed_ms_, kPauseMs)) {
        is_new_ = false;
    }
    sensor_ = sensor;
    return is_new_;
}

}  // namespace ot3::hybrid
