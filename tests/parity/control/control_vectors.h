#pragma once

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "json.h"
#include "vectors.h"

namespace ot3::test {

/// A float of the vectors: [hex bits, readable value]. Only the bits count.
inline float float_of(const json::Value& pair) {
    return std::bit_cast<float>(hexadecimal(pair[0].text()));
}

/// Counts compared values and shows the first differences.
class Comparison {
public:
    /// Names the place that the next comparisons belong to.
    void at(std::string sequence, std::size_t row) {
        sequence_ = std::move(sequence);
        row_ = row;
    }

    /// Floats are the same if their bits are; any NaN equals any NaN.
    void same(const char* what, const json::Value& expected, float actual) {
        const float value = float_of(expected);
        const bool equal = (std::isnan(value) && std::isnan(actual)) ||
                           std::bit_cast<std::uint32_t>(value) == std::bit_cast<std::uint32_t>(actual);
        note(equal, what, value, actual);
    }

    template <typename Integer>
        requires std::is_integral_v<Integer>
    void same(const char* what, const json::Value& expected, Integer actual) {
        note(expected.number() == static_cast<double>(actual), what, expected.number(), static_cast<double>(actual));
    }

    void same(const char* what, const std::string& expected, const std::string& actual) {
        note(expected == actual, what, expected, actual);
    }

    /// To be called at the end: no difference, and exactly as many comparisons as the vectors hold.
    void finish(std::size_t expected_count) const {
        MESSAGE(compared_, " values compared, ", different_, " different");
        CHECK(different_ == 0);
        CHECK(compared_ == expected_count);
    }

    [[nodiscard]] std::size_t different() const { return different_; }

private:
    template <typename T>
    void note(bool equal, const char* what, const T& expected, const T& actual) {
        constexpr std::size_t kShown = 12;
        ++compared_;
        if (equal) {
            return;
        }
        ++different_;
        if (different_ <= kShown) {
            std::ostringstream line;
            line.precision(9);
            line << sequence_ << ", row " << row_ << ", " << what << ": expected " << expected << ", got " << actual;
            MESSAGE(line.str());
        }
    }

    std::string sequence_;
    std::size_t row_ = 0;
    std::size_t compared_ = 0;
    std::size_t different_ = 0;
};

}  // namespace ot3::test
