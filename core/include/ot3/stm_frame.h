#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ot3::link {

/// Frames between the ESP32 and the STM32 (spec 02, 4.2): start byte, two nibbles for each of ID, payload and a 16-bit
/// checksum that is sent as 0 and never looked at, stop byte.
inline constexpr std::uint8_t kFrameStart = 0xA0;
inline constexpr std::uint8_t kFrameStop = 0x60;
inline constexpr std::size_t kChecksumBytes = 2;

enum class StmMessageId : std::uint8_t {
    StatusRequest = 1,
    StatusAnswer = 2,
    SensorReport = 3,
    OpenThermRequest = 4,
    OpenThermAnswer = 5,
    StreamStart = 100,
};

/// A frame ready for the UART.
class OutgoingFrame {
public:
    OutgoingFrame(StmMessageId id, std::span<const std::uint8_t> payload);

    [[nodiscard]] std::span<const std::uint8_t> bytes() const { return std::span(bytes_).first(size_); }

private:
    static constexpr std::size_t kMaxPayload = 4;
    static constexpr std::size_t kMaxSize = 2 + (2 * (1 + kMaxPayload + kChecksumBytes));

    void append(std::uint8_t byte);
    void append_nibbles(std::uint8_t byte);

    std::array<std::uint8_t, kMaxSize> bytes_{};
    std::size_t size_ = 0;
};

/// Sent once at start-up; the answer is accepted and ignored (spec 02, 4.1).
[[nodiscard]] OutgoingFrame encode_status_request();

[[nodiscard]] OutgoingFrame encode_opentherm_request(std::uint32_t word);

}  // namespace ot3::link
