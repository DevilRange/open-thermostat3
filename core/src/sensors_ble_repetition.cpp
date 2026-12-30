#include "ot3/sensors_ble_repetition.h"

#include <algorithm>

#include "ot3/elapsed.h"

namespace ot3::sensors {

void RepetitionWatch::packet_arrived(std::uint32_t now_ms, const ThermometerPacket& packet, bool was_silent) {
    constexpr std::uint32_t kLongestGapMs = 5 * 60'000;  // a counter could go once around in a longer one
    constexpr std::uint32_t kRepeatingMs = 30 * 60'000;
    constexpr std::uint8_t kEnoughPackets = 20;

    const Contents news = {
        .temperature_c = packet.values.temperature_c,
        .humidity_raw = packet.humidity_raw,
        .battery_mv = packet.values.battery_mv,
        .counter = packet.counter,
    };
    const bool is_same = has_last_ && news == last_;
    const bool has_gap = was_silent || elapsed_ms(now_ms, last_ms_) > kLongestGapMs;
    counts_ = counts_ || (has_last_ && news.counter != last_.counter);
    last_ = news;
    last_ms_ = now_ms;
    has_last_ = true;
    if (!is_same || has_gap) {
        same_since_ms_ = now_ms;
        packets_ = 0;
    }
    packets_ = std::min<std::uint8_t>(packets_ + 1, kEnoughPackets);
    const bool is_long = packets_ == kEnoughPackets && has_elapsed(now_ms, same_since_ms_, kRepeatingMs);
    is_repeating_ = is_same && (is_repeating_ || (counts_ && is_long));
}

}  // namespace ot3::sensors
