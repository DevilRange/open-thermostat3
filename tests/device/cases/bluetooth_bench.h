// The Bluetooth thermometer on a bench: the part of the main loop that belongs to it, and a simulated radio.
#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

#include "bluetooth_part.h"
#include "ot3/board/time.h"
#include "sim/board.h"
#include "sim/kernel.h"

namespace ot3::device_test {

using app::BluetoothPart;
using control::RoomSource;
using sim::Broadcast;

inline constexpr std::string_view kAddress = "a4:c1:38:12:34:56";
inline constexpr std::uint32_t kPassMs = 51;

/// The custom format of a thermometer whose address ends with `last`.
inline Broadcast packet_with(std::int16_t hundredths_c, std::uint8_t counter, std::uint8_t last = 0x56) {
    const auto temperature = static_cast<std::uint16_t>(hundredths_c);
    return {
        .address = {0xA4, 0xC1, 0x38, 0x12, 0x34, last},
        .rssi_dbm = -60,
        .data = {0x12, 0x16, 0x1A, 0x18, last, 0x34, 0x12, 0x38, 0xC1, 0xA4, static_cast<std::uint8_t>(temperature),
                 static_cast<std::uint8_t>(temperature >> 8U), 0x7C, 0x15, 0x86, 0x0B, 0x4D, counter, 0x05},
    };
}

struct Bench {
    sim::Board& board;
    BluetoothPart& part;
    RoomSource source = RoomSource::Ble;
    std::string_view address = kAddress;

    void run_for(std::uint32_t milliseconds) {
        const std::uint32_t start_ms = board::now_ms();
        while (board::now_ms() - start_ms < milliseconds) {
            pass();
        }
    }
    void pass() {
        part.pass(board::now_ms(), source, address);
        board::wait_ms(kPassMs);
    }
    void hear(const Broadcast& packet) {
        board.radio().send(packet);
        pass();
        pass();
    }
    [[nodiscard]] control::SensorReading reading() const { return part.reading(board::now_ms()); }
    [[nodiscard]] bool has_failed() const { return reading().ready && !reading().good; }
};

/// Runs `body` as the main loop. `prepare` changes the hardware before the radio starts.
inline sim::Trace run_bench(const std::function<void(Bench&)>& body,
                            const std::function<void(sim::BluetoothRadio&)>& prepare = {},
                            std::uint32_t end_ms = 3'600'000) {
    sim::Trace trace;
    sim::Kernel kernel(trace);
    sim::Board board(kernel);
    if (prepare) {
        prepare(board.radio());
    }
    bool finished = false;
    kernel.start_main([&] {
        BluetoothPart part;
        part.set_up();
        part.start_radio();
        Bench bench{.board = board, .part = part};
        body(bench);
        finished = true;
        board::wait_ms(end_ms);  // the host still has packets for `part`
    });
    kernel.run_until(end_ms);
    CHECK(finished);
    return trace;
}

}  // namespace ot3::device_test
