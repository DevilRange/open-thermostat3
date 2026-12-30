#include "ot3/sensors_ble_scan_list.h"

#include <algorithm>

namespace ot3::sensors {

void ScanList::clear(std::string_view chosen_address) {
    chosen_ = usable_address(chosen_address);
    size_ = 0;
}

void ScanList::add(const Advertisement& advertisement) {
    const ThermometerPacket packet = read_packet(advertisement, deviations_);
    if (packet.kind == PacketKind::Ignored || contains(advertisement.sender)) {
        return;
    }
    if (size_ == kMost) {
        if (!is_chosen(advertisement.sender)) {
            return;
        }
        --size_;  // the one found last makes room
    }
    FoundThermometer& device = std::span(devices_)[size_];
    device.address = advertisement.sender;
    device.values = packet.values;
    device.rssi_dbm = advertisement.rssi_dbm;
    device.is_connectable = packet.kind == PacketKind::Stock;
    ++size_;
}

/// Only with BTHome: it fills the list sooner than in the original.
bool ScanList::is_chosen(const BleAddress& address) const {
    return deviations_.reads_bthome && is_configured(address, {chosen_.data(), chosen_.size()});
}

bool ScanList::contains(const BleAddress& address) const {
    return std::ranges::any_of(devices(),
                               [&address](const FoundThermometer& device) { return device.address == address; });
}

}  // namespace ot3::sensors
