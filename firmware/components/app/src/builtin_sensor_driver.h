#pragma once

#include <cstdint>

#include "ot3/board/aht20.h"
#include "ot3/builtin_sensor.h"

namespace ot3::app {

/// Connects the AHT20 with the rules in core/.
///
/// The first start waits for the sensor, as in the original, while the display is still dark. If it fails, the core
/// asks again every 5 s for ever, in every unit (F04). These starts must not hold up the display: they go on in work(),
/// and the core gets the result with its next question, so a sensor that comes back is used 5 s later than in the
/// original.
class BuiltinSensorDriver final : public control::BuiltinSensorPort {
public:
    explicit BuiltinSensorDriver(board::I2cBus& bus) : chip_(bus) {}

    /// In every pass of the main loop.
    void work(std::uint32_t now_ms);

    [[nodiscard]] bool initialise() override;
    [[nodiscard]] bool start_measurement() override { return chip_.start_measurement(); }
    [[nodiscard]] control::RawMeasurement read_measurement() override;

private:
    enum class State : std::uint8_t { New, Failed, Starting, Works };

    void finish_start() { state_ = chip_.works() ? State::Works : State::Failed; }

    board::Aht20 chip_;
    State state_ = State::New;
    std::uint32_t step_ms_ = 0;   // the last step of the start
    std::uint32_t pause_ms_ = 0;  // until the next one
};

}  // namespace ot3::app
