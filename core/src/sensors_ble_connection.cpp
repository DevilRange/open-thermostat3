#include "ot3/sensors_ble_connection.h"

#include <algorithm>
#include <cstddef>

#include "ot3/deadline.h"
#include "ot3/elapsed.h"

namespace ot3::sensors {

std::uint8_t battery_percent(std::uint16_t battery_mv) {
    constexpr int kEmptyMv = 2200;
    constexpr int kFullMv = 3100;
    constexpr int kMvPerPercent = 9;
    return static_cast<std::uint8_t>((std::clamp(int{battery_mv}, kEmptyMv, kFullMv) - kEmptyMv) / kMvPerPercent);
}

std::optional<ThermometerValues> decode_connected_value(std::span<const std::uint8_t> value) {
    constexpr std::size_t kSize = 5;
    constexpr std::size_t kHumidityAt = 2;
    constexpr std::size_t kBatteryMvAt = 3;
    constexpr float kCPerStep = 0.01F;
    if (value.size() < kSize) {
        return std::nullopt;
    }
    const auto temperature_raw = static_cast<std::int16_t>(read_low_byte_first(value, 0));
    const std::uint16_t battery_mv = read_low_byte_first(value, kBatteryMvAt);
    return ThermometerValues{
        // Not divided by 100 as in the custom format: that gives other bits for a quarter of all values.
        .temperature_c = static_cast<float>(temperature_raw) * kCPerStep,
        .humidity_percent = value[kHumidityAt],
        .battery_mv = battery_mv,
        .battery_percent = battery_percent(battery_mv),
    };
}

void ReadSchedule::switch_off() {
    is_on_ = false;
    is_resting_ = false;
    is_cut_ = step_ != ReadStep::None;
}

void ReadSchedule::update(std::uint32_t now_ms) {
    is_planned_ = is_planned_ && !is_time(now_ms);
}

bool ReadSchedule::is_time(std::uint32_t now_ms) const {
    return control::deadline_passed(now_ms, next_read_ms_);
}

bool ReadSchedule::is_due(std::uint32_t now_ms) const {
    const bool is_unplanned = unplanned_read_is_due_ && !is_planned_;
    return is_on_ && step_ == ReadStep::None && (is_unplanned || is_time(now_ms));
}

void ReadSchedule::start(std::uint32_t now_ms) {
    ++number_;
    is_resting_ = false;
    step_ = ReadStep::Connect;
    step_started_ms_ = now_ms;
}

void ReadSchedule::next_step(std::uint32_t now_ms) {
    switch (step_) {
        case ReadStep::Connect:
            step_ = knows_handles_ ? ReadStep::ReadValue : ReadStep::FindService;
            break;
        case ReadStep::FindService:
            step_ = ReadStep::FindCharacteristic;
            break;
        case ReadStep::FindCharacteristic:
            step_ = ReadStep::ReadValue;
            break;
        case ReadStep::None:
        case ReadStep::ReadValue:
            return;
    }
    step_started_ms_ = now_ms;
}

bool ReadSchedule::has_timed_out(std::uint32_t now_ms) const {
    constexpr std::uint32_t kConnectMs = 12'000;
    constexpr std::uint32_t kFurtherStepMs = 5'000;
    const std::uint32_t limit_ms = step_ == ReadStep::Connect ? kConnectMs : kFurtherStepMs;
    return step_ != ReadStep::None && has_elapsed(now_ms, step_started_ms_, limit_ms);
}

void ReadSchedule::succeed(std::uint32_t now_ms, std::uint32_t close_delay_ms) {
    constexpr std::uint32_t kPauseMs = 120'000;
    knows_handles_ = true;
    is_resting_ = is_on_;
    plan(now_ms + close_delay_ms + kPauseMs);
}

void ReadSchedule::fail(std::uint32_t now_ms, std::uint32_t pause_ms) {
    const bool must_close = step_ != ReadStep::Connect && !is_cut_;
    knows_handles_ = false;
    plan(now_ms + pause_ms + (must_close ? kCloseDelayMs : 0));
}

void ReadSchedule::plan(std::uint32_t due_ms) {
    step_ = ReadStep::None;
    is_cut_ = false;
    next_read_ms_ = due_ms;
    is_planned_ = true;
}

void ReadGuard::read_started(std::uint32_t now_ms) {
    since_ms_ = now_ms;
    state_ = State::Reading;
}

ReadGuard::Action ReadGuard::check(std::uint32_t now_ms, bool is_connected_mode) {
    constexpr std::uint32_t kLimitMs = 68'000;
    if (state_ == State::Idle || !has_elapsed(now_ms, since_ms_, kLimitMs)) {
        return Action::None;
    }
    if (state_ == State::Reading) {
        since_ms_ = now_ms;
        state_ = State::StackRestarted;
        return Action::RestartStack;
    }
    // Only a packet after the restart of the stack switches connected mode on again.
    return is_connected_mode ? Action::RestartUnit : Action::None;
}

}  // namespace ot3::sensors
