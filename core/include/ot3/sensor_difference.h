#pragma once

#include <cstdint>
#include <optional>

#include "ot3/control_settings.h"

namespace ot3::control {

/// One certain sensor: another Bluetooth thermometer is another one, although the source is the same.
struct RoomSensor {
    RoomSource source = RoomSource::Builtin;
    sensors::BleAddressText ble_address{};  ///< all 0 for every other source

    friend bool operator==(const RoomSensor&, const RoomSensor&) = default;
};

/// The one that the settings name.
[[nodiscard]] RoomSensor room_sensor(const SensorSettings& settings);

/// What is kept over a restart.
struct StoredDifference {
    RoomSensor sensor;  ///< the other sensor
    float difference_k = 0.0F;
};

/// By how much the chosen room sensor differs from the built-in one, which sits in a warm case (F01, 5). A slow average
/// over the time in which both have good values.
class SensorDifference {
public:
    /// To be called in every settings pass with the chosen sensor, which is not the built-in one. Another one than
    /// before starts from nothing.
    void choose(const RoomSensor& sensor);
    /// To be called in every settings pass in which both have a good value, with the present difference. More than 3 K
    /// counts as 3 K.
    void observe(std::uint32_t now_ms, float difference_k);

    /// Nothing until enough is known.
    [[nodiscard]] std::optional<float> learned_k() const;

    /// Once, before the first pass. False if the value cannot be one of ours. It counts only if its sensor is chosen,
    /// so nobody has to delete it when another one is.
    [[nodiscard]] bool restore(const StoredDifference& stored);
    /// What is to be stored now, told once; at most every 24 h.
    [[nodiscard]] std::optional<StoredDifference> take_to_store(std::uint32_t now_ms);
    /// What was told last could not be stored: it is told again after 24 h, also if it has not changed.
    void note_refused_write();

private:
    void forget();

    float average_k_ = 0.0F;
    float stored_k_ = 0.0F;
    std::uint32_t observed_ms_ = 0;   // the last observation that counted
    std::uint32_t stored_ms_ = 0;     // for a restored value the start, because the real time is not known
    std::uint16_t observations_ = 0;  // one a minute; stops at the window of the average
    RoomSensor sensor_;
    bool is_stored_ = false;          // `stored_k_` belongs to this sensor
    bool has_stored_before_ = false;  // so `stored_ms_` counts
};

}  // namespace ot3::control
