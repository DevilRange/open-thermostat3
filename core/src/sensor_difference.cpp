#include "ot3/sensor_difference.h"

#include <algorithm>
#include <cmath>

#include "ot3/elapsed.h"
#include "ot3/fallback_limits.h"

namespace ot3::control {

namespace {

constexpr std::uint16_t kEnough = 6 * 60;   // observations: 6 h
constexpr std::uint16_t kWindow = 24 * 60;  // a whole day: the case is warmer while the screen is on
constexpr float kLargestDifferenceK = 3.0F;

}  // namespace

RoomSensor room_sensor(const SensorSettings& settings) {
    const bool is_ble = settings.room_source == RoomSource::Ble;
    return {.source = settings.room_source, .ble_address = is_ble ? settings.ble_address : sensors::BleAddressText{}};
}

void SensorDifference::choose(const RoomSensor& sensor) {
    if (sensor != sensor_) {
        sensor_ = sensor;
        forget();
    }
}

void SensorDifference::forget() {
    observations_ = 0;
    is_stored_ = false;
}

void SensorDifference::observe(std::uint32_t now_ms, float difference_k) {
    const bool is_due = observations_ == 0 || has_elapsed(now_ms, observed_ms_, fallback::kMinuteMs);
    if (!is_due || !std::isfinite(difference_k)) {
        return;
    }
    observed_ms_ = now_ms;
    if (observations_ < kWindow) {
        ++observations_;
    }
    // Each value for itself, not the average: 60 degrees by mistake must not weigh as much as hours of good values.
    const float limited_k = std::clamp(difference_k, -kLargestDifferenceK, kLargestDifferenceK);
    // At first the plain average, later one that forgets.
    average_k_ += (limited_k - average_k_) / static_cast<float>(observations_);
}

std::optional<float> SensorDifference::learned_k() const {
    return observations_ >= kEnough ? std::optional(average_k_) : std::nullopt;
}

bool SensorDifference::restore(const StoredDifference& stored) {
    const RoomSource source = stored.sensor.source;
    const bool is_possible = source != RoomSource::Builtin && source <= RoomSource::External;
    const bool is_ours = is_possible && std::fabs(stored.difference_k) <= kLargestDifferenceK;  // false for NaN too
    if (is_ours) {
        sensor_ = stored.sensor;
        average_k_ = stored.difference_k;
        stored_k_ = stored.difference_k;
        observations_ = kEnough;
        is_stored_ = true;
        has_stored_before_ = true;
    }
    return is_ours;
}

std::optional<StoredDifference> SensorDifference::take_to_store(std::uint32_t now_ms) {
    constexpr std::uint32_t kStoreEveryMs = 24 * fallback::kHourMs;
    constexpr float kWorthStoringK = 0.1F;
    const bool is_news = !is_stored_ || std::fabs(average_k_ - stored_k_) >= kWorthStoringK;
    const bool is_allowed = !has_stored_before_ || has_elapsed(now_ms, stored_ms_, kStoreEveryMs);
    if (observations_ < kEnough || !is_news || !is_allowed) {
        return std::nullopt;
    }
    stored_k_ = average_k_;
    stored_ms_ = now_ms;
    is_stored_ = true;
    has_stored_before_ = true;
    return StoredDifference{.sensor = sensor_, .difference_k = average_k_};
}

void SensorDifference::note_refused_write() {
    is_stored_ = false;  // `stored_ms_` stays: at most one try a day
}

}  // namespace ot3::control
