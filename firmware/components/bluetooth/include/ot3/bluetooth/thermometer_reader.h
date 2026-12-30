#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "ot3/board/pinned.h"
#include "ot3/sensors_ble_connection.h"
#include "ot3/sensors_ble_packet.h"

namespace ot3::bluetooth {

/// Reads a thermometer with the maker's firmware over a connection (spec 05b, 7.5), one step after the other. It
/// belongs to the main loop and never waits for the thermometer: NimBLE's task sends the results in a queue. The
/// caller watches the time limits and calls close() after every read, however it ended. As in the original there is no
/// pairing, and the connection has NimBLE's usual parameters.
class ThermometerReader : private board::Pinned {
public:
    enum class Outcome : std::uint8_t { Waiting, Done, Failed };

    /// Once, before NimBLE starts.
    void set_up();

    /// Begins a step, in the order of sensors::ReadSchedule, which leaves out the search if the last read has found the
    /// characteristic. A step that cannot begin has failed; false then, because NimBLE has refused it at once.
    bool begin(sensors::ReadStep step, const sensors::BleAddress& thermometer);
    /// How the step that began last goes. To be asked in every pass, also between two reads.
    [[nodiscard]] Outcome outcome();
    /// After ReadStep::ReadValue is done, until the next begin(). Of a longer value only the first kMostBytes.
    [[nodiscard]] std::span<const std::uint8_t> value() const { return std::span(value_).first(value_size_); }
    /// Of the open connection; 0 if it is not known.
    [[nodiscard]] std::int8_t signal_dbm() const;
    /// Ends the connection or the attempt to connect. The end of an attempt takes the radio a moment, in which no scan
    /// can start.
    void close();

    static constexpr std::size_t kMostBytes = 22;  // that a thermometer can send at once without other agreements

    /// What NimBLE's task tells.
    struct Message {
        enum class Kind : std::uint8_t { Connected, NotConnected, Found, SearchEnded, Failed, Value };
        Kind kind = Kind::Failed;
        std::uint8_t size = 0;
        std::uint16_t connection = 0;
        std::uint16_t first_handle = 0;  ///< of the service or of the value
        std::uint16_t last_handle = 0;   ///< of the service
        std::array<std::uint8_t, kMostBytes> value{};
    };
    void tell(const Message& message);

private:
    [[nodiscard]] int start(sensors::ReadStep step, const sensors::BleAddress& thermometer);
    void take(const Message& message);
    void take_connection(const Message& message);
    void take_result(const Message& message);

    static constexpr std::size_t kQueueEntries = 8;

    sensors::ReadStep step_ = sensors::ReadStep::None;
    Outcome outcome_ = Outcome::Failed;
    sensors::BleAddress thermometer_;
    std::optional<std::uint16_t> connection_;
    std::uint16_t first_found_ = 0;  // of the present search; 0 is no handle
    std::uint16_t last_found_ = 0;
    std::uint16_t service_first_ = 0;
    std::uint16_t service_last_ = 0;
    std::uint16_t value_handle_ = 0;  // stays for the next read
    std::array<std::uint8_t, kMostBytes> value_{};
    std::size_t value_size_ = 0;
    StaticQueue_t queue_control_{};
    std::array<std::uint8_t, kQueueEntries * sizeof(Message)> queue_memory_{};
    QueueHandle_t queue_ = nullptr;
};

}  // namespace ot3::bluetooth
