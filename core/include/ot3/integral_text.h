#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ot3::control {

/// The retained message "iterm" (spec 01, 4.12): the value and, if the clock is set, ";" and the Unix time.
struct IntegralMessage {
    float value = 0.0F;
    std::uint32_t unix_time_s = 0;  ///< 0 = none
};

/// The text of one message.
class IntegralText {
public:
    static constexpr std::size_t kMostCharacters = 24;  ///< the longest text is -1000000.0000;4294967295

    /// The caller makes sure that it fits.
    void append(std::string_view addition);
    void append(std::uint32_t number);

    [[nodiscard]] std::string_view view() const { return {characters_.data(), length_}; }

private:
    std::array<char, kMostCharacters> characters_{};
    std::size_t length_ = 0;
};

/// The value in a message of any content. Nothing if it is not a finite number.
[[nodiscard]] std::optional<float> parse_integral(std::string_view message);
/// The Unix time in a message of any content, 0 if it is missing or cannot be read.
[[nodiscard]] std::uint32_t parse_unix_time(std::string_view message);

/// Four decimals, rounded as "%.4f" does. A time of 0 is left out. A value that is not a number, or beyond +/-1000000,
/// gives "nan", which nobody can restore.
[[nodiscard]] IntegralText format_integral_message(const IntegralMessage& message);

}  // namespace ot3::control
