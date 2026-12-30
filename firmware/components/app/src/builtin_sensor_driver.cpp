#include "builtin_sensor_driver.h"

#include <optional>

#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "ot3/sensors_aht20.h"

namespace ot3::app {

bool BuiltinSensorDriver::initialise() {
    if (state_ == State::New) {
        static_cast<void>(chip_.start());
        finish_start();
    } else if (state_ == State::Failed) {
        chip_.begin_start();
        state_ = State::Starting;
        pause_ms_ = 0;
        work(board::now_ms());
    }
    return state_ == State::Works;
}

void BuiltinSensorDriver::work(std::uint32_t now_ms) {
    if (state_ != State::Starting || (pause_ms_ > 0 && !has_elapsed(now_ms, step_ms_, pause_ms_))) {
        return;
    }
    step_ms_ = now_ms;
    if (const std::optional<std::uint32_t> pause_ms = chip_.continue_start()) {
        pause_ms_ = *pause_ms;
    } else {
        finish_start();
    }
}

control::RawMeasurement BuiltinSensorDriver::read_measurement() {
    using Status = control::RawMeasurement::Status;
    const std::optional<board::Aht20::Measurement> measurement = chip_.read_measurement();
    if (!measurement.has_value()) {
        return {.status = Status::Failed};
    }
    return measurement->busy ? control::RawMeasurement{.status = Status::Busy}
                             : sensors::decode_aht20_result(measurement->answer);
}

}  // namespace ot3::app
