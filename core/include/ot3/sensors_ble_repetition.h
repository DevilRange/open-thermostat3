#pragma once

#include <cstdint>

#include "ot3/sensors_ble_packet.h"

namespace ot3::sensors {

/// Notices a thermometer whose sensor chip has died, so that it sends its last packet for ever (B161, rule 4 of
/// docs/features/F12-more-thermometers.md). A false alarm would take the sensor from a heating that works.
/// Therefore the thermometer has to be one that counts, and nothing may have changed for long and in many packets.
class RepetitionWatch {
public:
    /// Another thermometer or another way to its values: nothing is known yet.
    void start_again() { *this = {}; }
    /// A packet with values. `was_silent`: so long after the last one that the time between them is not certain.
    void packet_arrived(std::uint32_t now_ms, const ThermometerPacket& packet, bool was_silent);
    /// It has failed. The next packet that differs ends this.
    [[nodiscard]] bool is_repeating() const { return is_repeating_; }

private:
    struct Contents {
        float temperature_c = 0.0F;
        std::uint16_t humidity_raw = 0;
        std::uint16_t battery_mv = 0;
        std::uint8_t counter = 0;

        friend bool operator==(const Contents&, const Contents&) = default;
    };

    Contents last_;
    std::uint32_t last_ms_ = 0;
    std::uint32_t same_since_ms_ = 0;
    std::uint8_t packets_ = 0;  // that are the same, the first one included; not counted further than needed
    bool has_last_ = false;
    bool counts_ = false;  // its counter has changed at least once
    bool is_repeating_ = false;
};

}  // namespace ot3::sensors
