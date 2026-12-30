#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "ot3/board/i2c_bus.h"

namespace ot3::board {

/// The built-in temperature and humidity sensor: only the transfers of specs/05e, section 7. When they happen and what
/// the bytes mean is decided in core/.
class Aht20 : private Pinned {
public:
    static constexpr std::size_t kAnswerBytes = 7;  ///< status, humidity, temperature, checksum
    using Answer = std::array<std::uint8_t, kAnswerBytes>;
    struct Measurement {
        bool busy = false;
        Answer answer{};
    };

    explicit Aht20(I2cBus& bus) : bus_(bus), device_(bus, kTimeoutMs) {}

    /// Looks for the sensor and calibrates it if necessary. Takes 40 to 250 ms.
    [[nodiscard]] bool start();
    /// The same in steps, for a caller that cannot wait: begin_start() once, then continue_start() until it returns
    /// nothing. Otherwise it returns after how many milliseconds the next step is due. At the end works() is the
    /// result. No step takes longer than one transfer that gets no answer (50 ms): the first of them ends the start.
    void begin_start();
    [[nodiscard]] std::optional<std::uint32_t> continue_start();
    [[nodiscard]] bool works() const { return works_; }

    [[nodiscard]] bool start_measurement();
    /// Nothing if a transfer failed.
    [[nodiscard]] std::optional<Measurement> read_measurement();

private:
    static constexpr int kTimeoutMs = 50;
    enum class Step : std::uint8_t { Probe, ProbeAgain, Calibrate, WaitForCalibration };

    std::optional<std::uint32_t> finish(bool works);
    [[nodiscard]] std::optional<std::uint8_t> read_status();
    [[nodiscard]] std::optional<std::uint32_t> check_calibration();
    [[nodiscard]] std::optional<std::uint32_t> calibrate();
    [[nodiscard]] std::optional<std::uint32_t> wait_for_calibration();

    I2cBus& bus_;
    I2cDevice device_;
    Step step_ = Step::Probe;
    int busy_polls_ = 0;
    bool ends_at_first_failure_ = false;  ///< start() goes on, as in the original
    bool works_ = false;
};

}  // namespace ot3::board
