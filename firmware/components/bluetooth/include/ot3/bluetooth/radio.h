#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "ot3/board/pinned.h"
#include "ot3/sensors_ble_packet.h"

namespace ot3::bluetooth {

/// A packet of a thermometer as it came from the radio, with room for the longest one of Bluetooth 4.
struct Packet {
    static constexpr std::size_t kMostBytes = 31;

    sensors::BleAddress sender;
    std::int8_t rssi_dbm = 0;
    std::uint8_t size = 0;
    std::array<std::uint8_t, kMostBytes> data{};
};

/// The same for the decoders. It points into the packet.
[[nodiscard]] inline sensors::Advertisement advertisement(const Packet& packet) {
    return {.sender = packet.sender, .rssi_dbm = packet.rssi_dbm, .data = std::span(packet.data).first(packet.size)};
}

/// The radio, through NimBLE. Its task `nimble_host` hands the packets of thermometers over in a queue; everything
/// else is called by the main loop. A radio that does not start or stops answering is silent, nothing more: neither
/// the heating nor the other parts wait for it.
class Radio : private board::Pinned {
public:
    /// Once, before the main loop asks for anything and before start().
    void set_up();
    /// Starts radio and NimBLE. Once, in the task `OT Init`. ESP-IDF sets no time limit here; until it has returned,
    /// is_ready() is false.
    void start();
    /// It has started and answers. NimBLE goes on trying by itself if the radio stops answering.
    [[nodiscard]] bool is_ready() const;

    /// Listens for so long. False if it cannot; then the caller tries again later. Waits for the radio, normally less
    /// than a millisecond, at most the 2 s that NimBLE gives a command.
    [[nodiscard]] bool start_scan(std::uint32_t duration_ms);
    void stop_scan() const;
    [[nodiscard]] bool is_scanning() const;
    /// Also after the attempt was given up, until the radio has reported its end.
    [[nodiscard]] bool is_connecting() const;

    /// NimBLE forgets everything that is under way and starts the radio anew. It is not stopped for that and takes no
    /// memory. Returns at once; is_ready() is false until it is done. If the radio does not answer this either, NimBLE
    /// goes on trying, 2 s for each time.
    void reset();

    /// The oldest packet that waits. If more than kQueueEntries wait, the newer ones are lost, as if they had not been
    /// heard.
    [[nodiscard]] std::optional<Packet> take_packet();
    static constexpr std::size_t kQueueEntries = 16;

    /// From the task `nimble_host`: any packet of any device. Those that no decoder knows do not enter the queue.
    void heard(const sensors::Advertisement& advertisement);

private:
    std::atomic<bool> has_started_ = false;
    std::optional<std::uint32_t> reset_after_;  // so often had NimBLE got in step with the radio at the last reset
    StaticQueue_t queue_control_{};
    std::array<std::uint8_t, kQueueEntries * sizeof(Packet)> queue_memory_{};
    QueueHandle_t queue_ = nullptr;
};

}  // namespace ot3::bluetooth
