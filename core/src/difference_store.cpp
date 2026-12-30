#include "ot3/difference_store.h"

#include <array>
#include <bit>
#include <cstddef>
#include <optional>
#include <string_view>

#include "ot3/our_entries.h"

namespace ot3::control {

namespace {

constexpr std::string_view kKey = our_entries::kSensorDifference;

/// The entry, without gaps.
struct Entry {
    std::uint8_t source = 0;
    sensors::BleAddressText ble_address{};
    std::array<std::byte, sizeof(float)> difference{};
};
using EntryBytes = std::array<std::byte, sizeof(Entry)>;
static_assert(sizeof(Entry) == sizeof(std::uint8_t) + sizeof(sensors::BleAddressText) + sizeof(float));

}  // namespace

void restore_difference(SensorDifference& difference, Storage& storage) {
    EntryBytes bytes{};
    if (storage.read(kKey, StoredType::Blob, bytes) != bytes.size()) {
        return;
    }
    const auto entry = std::bit_cast<Entry>(bytes);
    (void)difference.restore({
        .sensor = {.source = static_cast<RoomSource>(entry.source), .ble_address = entry.ble_address},
        .difference_k = std::bit_cast<float>(entry.difference),
    });
}

bool store_difference(SensorDifference& difference, Storage& storage, std::uint32_t now_ms) {
    const std::optional<StoredDifference> news = difference.take_to_store(now_ms);
    if (!news.has_value()) {
        return true;
    }
    const Entry entry{
        .source = static_cast<std::uint8_t>(news->sensor.source),
        .ble_address = news->sensor.ble_address,
        .difference = std::bit_cast<std::array<std::byte, sizeof(float)>>(news->difference_k),
    };
    const bool is_written = storage.write(kKey, StoredType::Blob, std::bit_cast<EntryBytes>(entry));
    if (!is_written) {
        difference.note_refused_write();
    }
    return is_written;
}

}  // namespace ot3::control
