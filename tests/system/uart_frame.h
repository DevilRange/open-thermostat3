#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

/// Frames between thermostat and STM32 (spec 02, 4.2). Written separately from core/, like ot_word.h.
namespace ot3::sim {

namespace frame_id {
inline constexpr std::uint8_t kStatusRequest = 1;
inline constexpr std::uint8_t kStatusAnswer = 2;
inline constexpr std::uint8_t kSensors = 3;
inline constexpr std::uint8_t kOpenThermRequest = 4;
inline constexpr std::uint8_t kOpenThermAnswer = 5;
}  // namespace frame_id

namespace answer_status {
inline constexpr std::uint8_t kSuccess = 1;
inline constexpr std::uint8_t kInvalid = 2;
inline constexpr std::uint8_t kTimeout = 3;
}  // namespace answer_status

void append_frame(std::vector<std::uint8_t>& stream, std::uint8_t id, std::span<const std::uint8_t> payload);

[[nodiscard]] std::array<std::uint8_t, 4> little_endian(std::uint32_t value);
[[nodiscard]] std::uint32_t from_little_endian(std::span<const std::uint8_t, 4> data);

struct UartFrame {
    std::uint8_t id = 0;
    std::vector<std::uint8_t> payload;
};

/// Finds the frames in a stream of bytes. Damaged frames are dropped.
class FrameReader {
public:
    [[nodiscard]] std::optional<UartFrame> push(std::uint8_t byte);

private:
    static constexpr std::size_t kMaxNibbles = 64;
    bool inside_ = false;
    std::vector<std::uint8_t> nibbles_;
};

}  // namespace ot3::sim
