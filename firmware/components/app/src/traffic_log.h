#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ot3/board/pinned.h"
#include "ot3/mqtt_log.h"
#include "ot3/ot_traffic.h"

namespace ot3::app {

/// The words on the OpenTherm line that wait to be sent to the broker (spec 03d, 4.5). The OpenTherm task adds them,
/// the main loop takes them away. They change hands in a queue, so that the OpenTherm task never waits for the main
/// loop.
class TrafficLog : private board::Pinned {
public:
    struct Memory {
        std::array<std::uint8_t, mqtt::kMostLogEntries * sizeof(link::TrafficEntry)> arriving{};  ///< of the queue
        std::array<link::TrafficEntry, mqtt::kMostLogEntries> kept{};  ///< belongs to the main loop, the oldest first
    };

    /// Whatever stands in `memory` is forgotten.
    explicit TrafficLog(Memory& memory);

    /// Words that wait already stay when it is switched off.
    void collect(bool on) { collects_ = on; }

    /// By the OpenTherm task. A full log drops its oldest word.
    void add(const link::TrafficEntry& entry);

    /// By the main loop: the oldest first, valid until the next call of this or drop().
    [[nodiscard]] std::span<const link::TrafficEntry> waiting();
    /// By the main loop: takes away the first `count` words of the last waiting().
    void drop(std::size_t count);

private:
    Memory& memory_;
    std::atomic<bool> collects_ = false;
    StaticQueue_t queue_control_{};
    QueueHandle_t arriving_;
    std::size_t kept_ = 0;
};

}  // namespace ot3::app
