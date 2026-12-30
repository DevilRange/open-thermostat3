#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <string_view>

#include "ot3/sensors_ble_packet.h"
#include "sim/board.h"

/// Entries of the flash storage as an earlier run of the unit has left them.
namespace ot3::device_test {

inline sim::FlashEntry text_entry(std::string_view text) {
    sim::FlashEntry entry{.type = 's', .content = {text.begin(), text.end()}};
    entry.content.push_back(0);
    return entry;
}

inline sim::FlashEntry number_entry(float value) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(float)>>(value);
    return {.type = 'x', .content = {bytes.begin(), bytes.end()}};
}

/// `roomSensDiff`: how much this room sensor shows more than the built-in one. The address is empty if it has none.
inline sim::FlashEntry difference_entry(std::uint8_t source, std::string_view ble_address, float difference_k) {
    sensors::BleAddressText address{};
    std::ranges::copy(ble_address, address.begin());
    sim::FlashEntry entry{.type = 'x', .content = {source}};
    entry.content.insert(entry.content.end(), address.begin(), address.end());
    const sim::Bytes number = number_entry(difference_k).content;
    entry.content.insert(entry.content.end(), number.begin(), number.end());
    return entry;
}

}  // namespace ot3::device_test
