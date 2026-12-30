#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "ot3/sensor_deviations.h"

namespace ot3::sensors {

/// Address of a Bluetooth device, in the order in which it is written.
struct BleAddress {
    static constexpr std::size_t kSize = 6;
    static constexpr std::size_t kTextSize = 17;  // two digits for each byte, five colons

    std::array<std::uint8_t, kSize> bytes{};

    friend bool operator==(const BleAddress&, const BleAddress&) = default;
};

/// "a4:c1:38:01:02:03", lower case, without an end mark.
using BleAddressText = std::array<char, BleAddress::kTextSize>;
[[nodiscard]] BleAddressText to_text(const BleAddress& address);
/// The address from the settings; all 0 if it cannot be one, because it does not have 17 characters.
[[nodiscard]] BleAddressText usable_address(std::string_view address);

/// True if this text is the address, compared character by character as in the original: upper case does not match.
[[nodiscard]] bool is_configured(const BleAddress& address, std::string_view configured_address);

/// One packet from the radio, of any type. All of it is untrusted.
struct Advertisement {
    BleAddress sender;
    std::int8_t rssi_dbm = 0;
    std::span<const std::uint8_t> data;
};

/// What a thermometer tells about itself.
struct ThermometerValues {
    float temperature_c = 0.0F;
    std::uint8_t humidity_percent = 0;
    std::uint16_t battery_mv = 0;
    std::uint8_t battery_percent = 0;
    bool tells_battery_mv = true;  ///< false only for BTHome without this value: not known, instead of really 0
    bool tells_battery_percent = true;
};

enum class PacketKind : std::uint8_t {
    Ignored,
    Custom,  ///< pvvx custom format with flags: carries values
    BtHome,  ///< BTHome v2 without encryption, with a temperature (B163)
    Stock,   ///< from the maker's firmware: its contents are not used, it has to be read over a connection
};

struct ThermometerPacket {
    PacketKind kind = PacketKind::Ignored;
    ThermometerValues values;        ///< all 0 for a stock packet; what a BTHome packet does not tell is 0
    std::uint16_t humidity_raw = 0;  ///< in 0.01 %
    std::uint8_t counter = 0;        ///< goes up with every new measurement
    bool is_empty = false;           ///< 0.00 degrees and 0 %: the sensor chip gave nothing (B162)
};

/// Finds out what a packet is (spec 05b, 7.1 to 7.3): only senders whose address starts with a4:c1:38 count, and only
/// the first service data in the packet. As in the original there are no plausibility limits, and neither the address
/// inside the data nor its flags are looked at.
[[nodiscard]] ThermometerPacket read_packet(const Advertisement& advertisement,
                                            const SensorDeviations& deviations = {});

/// How finely the packets tell the humidity.
inline constexpr unsigned kHumidityStepsPerPercent = 100;
/// The humidity as the original keeps it, in 8 bits: an impossible 256 % is shown as 0 % (vector "humidity raw 25600").
[[nodiscard]] constexpr std::uint8_t whole_percent(std::uint16_t humidity_raw) {
    constexpr unsigned kByteMask = 0xFF;
    return static_cast<std::uint8_t>((humidity_raw / kHumidityStepsPerPercent) & kByteMask);
}

/// The 16 bits that start at `offset`, low byte first. The caller has checked the length.
[[nodiscard]] std::uint16_t read_low_byte_first(std::span<const std::uint8_t> bytes, std::size_t offset);

}  // namespace ot3::sensors
