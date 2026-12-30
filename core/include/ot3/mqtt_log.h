#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/ot_traffic.h"

/// The OpenTherm log (spec 03d, 4.5).
namespace ot3::mqtt {

/// Setting `OtMqttOut`. Every other number means that there is no log.
enum class LogFormat : std::uint8_t { None = 0, Lines = 1, List = 2, LinesWithTime = 3, ListWithTime = 4 };

[[nodiscard]] LogFormat log_format(std::uint8_t setting);

/// Whether words have to be collected for the log. What was collected and not sent, at most kMostLogEntries, is kept
/// and goes out first when a log is switched on again.
[[nodiscard]] constexpr bool collects_log(std::uint8_t setting) {
    return setting != 0;
}
inline constexpr std::size_t kMostLogEntries = 50;

/// Memory that is enough for this number of entries in every format.
[[nodiscard]] constexpr std::size_t log_size(std::size_t entries) {
    constexpr std::string_view kLongestEntry = R"({"timestamp":4294967295,"command":"B80190000"},)";
    return (entries * kLongestEntry.size()) + 2;
}

/// The message with all entries; empty if there is nothing to send. Nothing if the buffer is too small. `all_digits`:
/// always 8 digits (B81, see link::TrafficLine).
[[nodiscard]] std::optional<std::string_view> write_log(LogFormat format, std::span<const link::TrafficEntry> entries,
                                                        bool all_digits, std::span<char> buffer);

}  // namespace ot3::mqtt
