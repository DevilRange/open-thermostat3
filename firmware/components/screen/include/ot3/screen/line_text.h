#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ot3::screen {

// Text for a label. Holds up to kCapacity bytes; a longer text ends visibly with "...".
class LineText {
public:
    static constexpr std::size_t kCapacity = 255;

    LineText& append(std::string_view part);
    LineText& append_whole(std::uint32_t value);
    // As printf("%.*f"): the exact binary value is rounded, halves to even; "nan", "inf" and "-0.0" exist.
    LineText& append_decimal(float value, int decimals);

    [[nodiscard]] const char* c_str() const { return bytes_.data(); }
    [[nodiscard]] std::string_view view() const { return {bytes_.data(), size_}; }

private:
    std::array<char, kCapacity + 1> bytes_{};
    std::size_t size_ = 0;
};

// Temperature as everywhere on the screen, for example "20.6°C".
[[nodiscard]] LineText temperature_text(float value_c, int decimals);
// The same for a measured one, with one decimal; "--°C" if there is none and `dashes`, otherwise "nan°C".
[[nodiscard]] LineText measured_text(float value_c, bool dashes);

}  // namespace ot3::screen
