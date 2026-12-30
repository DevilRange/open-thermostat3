#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ot3::link {

/// One word on the line, for the serial console, the log over MQTT and telemetry (spec 02, 4.9 "Diagnostic output").
struct TrafficEntry {
    std::uint32_t time_ms = 0;  ///< later than that of every entry before
    std::uint32_t word = 0;
    bool from_boiler = false;
};

/// The console line: T or B, the word in hexadecimal, line feed. With `all_digits` always 8 digits, otherwise at least
/// 4 (B81).
class TrafficLine {
public:
    TrafficLine(const TrafficEntry& entry, bool all_digits);
    [[nodiscard]] std::string_view text() const { return {text_.data(), size_}; }

private:
    static constexpr std::size_t kMaxDigits = 8;

    void append(char character);

    std::array<char, 1 + kMaxDigits + 1> text_{};
    std::size_t size_ = 0;
};

}  // namespace ot3::link
