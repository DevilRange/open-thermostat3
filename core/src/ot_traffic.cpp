#include "ot3/ot_traffic.h"

#include <span>

namespace ot3::link {

namespace {

constexpr std::string_view kDigits = "0123456789abcdef";
constexpr unsigned kDigitBits = 4;
constexpr std::uint32_t kDigitMask = 0xF;
constexpr unsigned kDigitsAlwaysShown = 4;  // in the original

}  // namespace

TrafficLine::TrafficLine(const TrafficEntry& entry, bool all_digits) {
    append(entry.from_boiler ? 'B' : 'T');
    bool is_shown = all_digits;
    for (unsigned left = kMaxDigits; left > 0; --left) {
        const std::uint32_t digit = (entry.word >> ((left - 1) * kDigitBits)) & kDigitMask;
        is_shown = is_shown || digit != 0 || left <= kDigitsAlwaysShown;
        if (is_shown) {
            append(kDigits[digit]);
        }
    }
    append('\n');
}

void TrafficLine::append(char character) {
    const std::span<char> buffer(text_);
    buffer[size_] = character;
    ++size_;
}

}  // namespace ot3::link
