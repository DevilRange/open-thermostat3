#include "ot3/sensors_ble_packet.h"

#include <algorithm>

#include "ot3/sensors_ble_bthome.h"

namespace ot3::sensors {

namespace {

constexpr std::array<std::uint8_t, 3> kKnownPrefix = {0xA4, 0xC1, 0x38};  // spec 05b, 7.1

constexpr std::uint8_t kServiceDataField = 0x16;
constexpr std::size_t kUuidSize = 2;
constexpr std::uint16_t kEnvironmentalSensing = 0x181A;
constexpr std::uint16_t kXiaomi = 0xFE95;
constexpr std::uint16_t kBtHome = 0xFCD2;

// The custom format after the UUID (spec 05b, 7.3; docs/research/ble-thermometers.md, section 4).
constexpr std::size_t kCustomSize = 15;
constexpr std::size_t kTemperatureAt = 6;
constexpr std::size_t kHumidityAt = 8;
constexpr std::size_t kBatteryMvAt = 10;
constexpr std::size_t kBatteryPercentAt = 12;
constexpr std::size_t kCounterAt = 13;

constexpr unsigned kByteBits = 8;

bool has_known_prefix(const BleAddress& address) {
    return std::equal(kKnownPrefix.begin(), kKnownPrefix.end(), address.bytes.begin());
}

/// UUID and contents of the first service data that is long enough for a UUID; empty if there is none. A field without
/// length or one that goes beyond the end is the end of the packet.
std::span<const std::uint8_t> first_service_data(std::span<const std::uint8_t> packet) {
    while (!packet.empty()) {
        const std::size_t length = packet.front();  // of type and contents
        if (length == 0 || length >= packet.size()) {
            break;
        }
        if (packet[1] == kServiceDataField && length > kUuidSize) {
            return packet.subspan(2, length - 1);
        }
        packet = packet.subspan(1 + length);
    }
    return {};
}

ThermometerPacket read_custom_format(std::span<const std::uint8_t> contents) {
    constexpr float kTemperatureStepsPerC = 100.0F;
    const auto temperature_raw = static_cast<std::int16_t>(read_low_byte_first(contents, kTemperatureAt));
    const std::uint16_t humidity_raw = read_low_byte_first(contents, kHumidityAt);
    return {
        .kind = PacketKind::Custom,
        .values =
            {
                .temperature_c = static_cast<float>(temperature_raw) / kTemperatureStepsPerC,
                .humidity_percent = whole_percent(humidity_raw),
                .battery_mv = read_low_byte_first(contents, kBatteryMvAt),
                .battery_percent = contents[kBatteryPercentAt],
            },
        .humidity_raw = humidity_raw,
        .counter = contents[kCounterAt],
        .is_empty = temperature_raw == 0 && humidity_raw == 0,
    };
}

/// The two packets of the stock LYWSD03MMC that the original knows by their sizes (spec 05b, 7.2).
bool is_stock_packet(std::size_t packet_size, std::size_t contents_size) {
    constexpr std::size_t kShortPacket = 21;
    constexpr std::size_t kContentsOfShortPacket = 14;
    constexpr std::size_t kLongPacket = 31;
    constexpr std::size_t kContentsOfLongPacket = 12;
    return (packet_size == kShortPacket && contents_size == kContentsOfShortPacket) ||
           (packet_size == kLongPacket && contents_size == kContentsOfLongPacket);
}

}  // namespace

BleAddressText to_text(const BleAddress& address) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    constexpr unsigned kDigitBits = 4;
    constexpr unsigned kDigitMask = 0xF;
    constexpr std::size_t kCharactersPerByte = 3;
    BleAddressText text{};
    text.fill(':');
    std::span<char> rest(text);
    for (const std::uint8_t byte : address.bytes) {
        rest[0] = kDigits[byte >> kDigitBits];
        rest[1] = kDigits[byte & kDigitMask];
        rest = rest.subspan(std::min(kCharactersPerByte, rest.size()));
    }
    return text;
}

BleAddressText usable_address(std::string_view address) {
    BleAddressText text{};
    if (address.size() == text.size()) {
        (void)address.copy(text.data(), text.size());
    }
    return text;
}

bool is_configured(const BleAddress& address, std::string_view configured_address) {
    const BleAddressText text = to_text(address);
    return configured_address == std::string_view(text.data(), text.size());
}

ThermometerPacket read_packet(const Advertisement& advertisement, const SensorDeviations& deviations) {
    if (!has_known_prefix(advertisement.sender)) {
        return {};
    }
    const std::span<const std::uint8_t> service_data = first_service_data(advertisement.data);
    if (service_data.empty()) {
        return {};
    }
    const std::uint16_t uuid = read_low_byte_first(service_data, 0);
    const std::span<const std::uint8_t> contents = service_data.subspan(kUuidSize);
    if (uuid == kEnvironmentalSensing && contents.size() == kCustomSize) {
        return read_custom_format(contents);
    }
    if (uuid == kXiaomi && is_stock_packet(advertisement.data.size(), contents.size())) {
        return {.kind = PacketKind::Stock, .values = {}};
    }
    if (uuid == kBtHome && deviations.reads_bthome) {
        return read_bthome(contents);
    }
    return {};
}

std::uint16_t read_low_byte_first(std::span<const std::uint8_t> bytes, std::size_t offset) {
    const unsigned high = bytes[offset + 1];
    return static_cast<std::uint16_t>((high << kByteBits) | bytes[offset]);
}

}  // namespace ot3::sensors
