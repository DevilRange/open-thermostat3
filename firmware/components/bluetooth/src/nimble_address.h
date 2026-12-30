#pragma once

#include <host/ble_gap.h>

#include <algorithm>
#include <iterator>

#include "ot3/sensors_ble_packet.h"

/// NimBLE has the last byte of an address first.
namespace ot3::bluetooth {

[[nodiscard]] inline sensors::BleAddress written_order(const ble_addr_t& address) {
    sensors::BleAddress written;
    std::ranges::reverse_copy(address.val, written.bytes.begin());
    return written;
}

/// As in the original every thermometer counts as one whose address does not change.
[[nodiscard]] inline ble_addr_t public_address(const sensors::BleAddress& written) {
    ble_addr_t address{};
    address.type = BLE_ADDR_PUBLIC;
    std::ranges::reverse_copy(written.bytes, std::begin(address.val));
    return address;
}

}  // namespace ot3::bluetooth
