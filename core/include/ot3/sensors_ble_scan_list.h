#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "ot3/sensors_ble_packet.h"

namespace ot3::sensors {

/// A thermometer that the user can choose.
struct FoundThermometer {
    BleAddress address;
    ThermometerValues values;  ///< all 0 if `is_connectable`
    std::int8_t rssi_dbm = 0;
    bool is_connectable = false;  ///< has the maker's firmware: its values need a connection
};

/// The thermometers found while the user searches (spec 05b, 7.1), in the order in which they were found.
class ScanList {
public:
    static constexpr std::size_t kMost = 10;

    explicit ScanList(const SensorDeviations& deviations = {}) : deviations_(deviations) {}

    /// A new search. The thermometer that is chosen now, if any, gets a place even if the list is full of others.
    void clear(std::string_view chosen_address = {});
    /// Takes a packet of any device. A device that is in the list keeps its first entry, and a new one is left out if
    /// the list is full.
    void add(const Advertisement& advertisement);
    [[nodiscard]] std::span<const FoundThermometer> devices() const { return std::span(devices_).first(size_); }

private:
    [[nodiscard]] bool contains(const BleAddress& address) const;
    [[nodiscard]] bool is_chosen(const BleAddress& address) const;

    SensorDeviations deviations_;
    BleAddressText chosen_{};
    std::array<FoundThermometer, kMost> devices_{};
    std::size_t size_ = 0;
};

}  // namespace ot3::sensors
