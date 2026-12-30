#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace ot3::board {

/// What is typed on the serial console: the chip's USB port, or UART 0 in the emulator. The log goes there too.
class ConsolePort {
public:
    /// False if reading could wait until somebody types: then read() must not be called. Writing works all the same.
    [[nodiscard]] static bool start();
    /// The characters that have arrived, at most as many as there is room for. Does not wait, if start() was true.
    [[nodiscard]] static std::size_t read(std::span<char> target);
    /// Any task may. With a cable but nobody who reads it waits up to 50 ms once, and then drops the text (ESP-IDF).
    static void write(std::string_view text);
    /// How many log lines have been written, may wrap.
    [[nodiscard]] static std::uint32_t log_lines();
};

}  // namespace ot3::board
