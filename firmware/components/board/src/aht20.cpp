#include "ot3/board/aht20.h"

#include "ot3/board/time.h"

namespace ot3::board {
namespace {

constexpr std::uint8_t kAddress = 0x38;
constexpr std::uint8_t kBusy = 0x80;
constexpr std::uint8_t kCalibrated = 0x08;
constexpr std::array<std::uint8_t, 3> kCalibrate{0xBE, 0x08, 0x00};
constexpr std::array<std::uint8_t, 3> kMeasure{0xAC, 0x33, 0x00};
constexpr std::uint32_t kSecondProbeAfterMs = 20;
constexpr std::uint32_t kPowerUpMs = 40;
constexpr std::uint32_t kMeasuringMs = 75;
constexpr int kMaxBusyPolls = 102;

}  // namespace

bool Aht20::start() {
    begin_start();
    ends_at_first_failure_ = false;
    while (const std::optional<std::uint32_t> pause_ms = continue_start()) {
        wait_ms(*pause_ms);
    }
    return works_;
}

void Aht20::begin_start() {
    device_.add(kAddress);
    step_ = Step::Probe;
    works_ = false;
    ends_at_first_failure_ = true;
}

std::optional<std::uint32_t> Aht20::continue_start() {
    switch (step_) {
        case Step::Probe:
        case Step::ProbeAgain:
            if (bus_.probe(kAddress)) {
                step_ = Step::Calibrate;
                return kPowerUpMs;
            }
            if (step_ == Step::ProbeAgain) {
                return finish(false);
            }
            step_ = Step::ProbeAgain;
            return kSecondProbeAfterMs;
        case Step::Calibrate:
            return check_calibration();
        case Step::WaitForCalibration:
            return wait_for_calibration();
    }
    return finish(false);
}

std::optional<std::uint32_t> Aht20::finish(bool works) {
    works_ = works;
    return std::nullopt;
}

std::optional<std::uint8_t> Aht20::read_status() {
    std::array<std::uint8_t, 1> status{};
    if (!device_.read(status)) {
        return std::nullopt;
    }
    return status[0];
}

/// A sensor that says it is calibrated is asked a second time, as in the original.
std::optional<std::uint32_t> Aht20::check_calibration() {
    const auto is_calibrated = [](std::optional<std::uint8_t> status) {
        return (status.value_or(0) & kCalibrated) != 0;
    };
    const std::optional<std::uint8_t> status = read_status();
    if (!status.has_value() && ends_at_first_failure_) {
        return finish(false);
    }
    return is_calibrated(status) ? finish(is_calibrated(read_status())) : calibrate();
}

std::optional<std::uint32_t> Aht20::calibrate() {
    if (!device_.write(kCalibrate) || !device_.write(kMeasure)) {
        return finish(false);
    }
    step_ = Step::WaitForCalibration;
    busy_polls_ = 0;
    return kMeasuringMs;
}

std::optional<std::uint32_t> Aht20::wait_for_calibration() {
    constexpr std::uint32_t kBetweenPollsMs = 1;
    if (busy_polls_ == kMaxBusyPolls) {
        return finish(false);
    }
    ++busy_polls_;
    const std::optional<std::uint8_t> status = read_status();
    if (!status.has_value() && ends_at_first_failure_) {
        return finish(false);
    }
    if (status.has_value() && (*status & kBusy) == 0) {
        return finish((*status & kCalibrated) != 0);
    }
    return kBetweenPollsMs;
}

bool Aht20::start_measurement() {
    return device_.write(kMeasure);
}

std::optional<Aht20::Measurement> Aht20::read_measurement() {
    const std::optional<std::uint8_t> status = read_status();
    if (!status.has_value()) {
        return std::nullopt;
    }
    Measurement measurement;
    measurement.busy = (*status & kBusy) != 0;
    if (!measurement.busy && !device_.read(measurement.answer)) {
        return std::nullopt;
    }
    return measurement;
}

}  // namespace ot3::board
