#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

/// Questions to a trace of tests/device/scenarios.h.
namespace ot3::device_test {

using Lines = std::vector<std::string>;

inline long count(const Lines& trace, const std::string& text) {
    return std::ranges::count_if(trace, [&](const std::string& line) { return line.find(text) != std::string::npos; });
}

inline double time_of(const std::string& line) {
    return std::stod(line.substr(line.find(':') + 1));
}

inline double time_of_first(const Lines& trace, const std::string& text) {
    const auto found =
        std::ranges::find_if(trace, [&](const std::string& line) { return line.find(text) != std::string::npos; });
    REQUIRE(found != trace.end());
    return time_of(*found);
}

/// The first one, for the message of a check; empty if there is none.
inline std::string line_with(const Lines& trace, const std::string& text) {
    const auto found =
        std::ranges::find_if(trace, [&](const std::string& line) { return line.find(text) != std::string::npos; });
    return found == trace.end() ? std::string() : *found;
}

/// The lines from one moment to another.
inline Lines between(const Lines& trace, double from_ms, double to_ms) {
    Lines part;
    std::ranges::copy_if(trace, std::back_inserter(part), [&](const std::string& line) {
        const double time_ms = time_of(line);
        return time_ms >= from_ms && time_ms < to_ms;
    });
    return part;
}

/// A word that went to the boiler.
struct SentWord {
    double time_ms = 0.0;
    std::uint32_t word = 0;
};

/// All of them, in their order. In the frame every half byte has a byte of its own, the lowest byte first.
inline std::vector<SentWord> words_to_boiler(const Lines& trace) {
    const std::string start = R"("uart": 1, "data": "a00004)";
    std::vector<SentWord> words;
    for (const std::string& line : trace) {
        const std::size_t found = line.find(start);
        if (found == std::string::npos) {
            continue;
        }
        SentWord sent{.time_ms = time_of(line)};
        for (std::size_t half = 0; half < 8; ++half) {
            const std::string digit = line.substr(found + start.size() + (2 * half) + 1, 1);
            const std::size_t shift = (4 * (half ^ 1U));
            sent.word |= static_cast<std::uint32_t>(std::stoul(digit, nullptr, 16)) << shift;
        }
        words.push_back(sent);
    }
    return words;
}

/// Those with this data ID, without their parity bit.
inline std::vector<std::uint32_t> words_with_id(const Lines& trace, std::uint8_t id) {
    std::vector<std::uint32_t> found;
    for (const SentWord& sent : words_to_boiler(trace)) {
        if (((sent.word >> 16U) & 0xFFU) == id) {
            found.push_back(sent.word & 0x7FFFFFFFU);
        }
    }
    return found;
}

}  // namespace ot3::device_test
