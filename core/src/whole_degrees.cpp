#include "ot3/whole_degrees.h"

#include <cstdint>
#include <limits>

namespace ot3 {

std::uint8_t whole_degrees(float value_c) {
    constexpr float kTooLarge = 4294967296.0F;   // 2^32
    constexpr float kTooSmall = -2147483648.0F;  // -2^31
    if (!(value_c < kTooLarge)) {                // written so that NaN takes this branch
        return std::numeric_limits<std::uint8_t>::max();
    }
    if (value_c <= kTooSmall) {
        return 0;
    }
    return static_cast<std::uint8_t>(static_cast<std::int64_t>(value_c));  // the low 8 bits
}

}  // namespace ot3
