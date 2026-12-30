#pragma once

#include <cstdint>

#include "ot3/ot_frame.h"

namespace ot3::test {

/// A word as the boiler sends it, with good parity. build_request() cannot make these: it only knows requests.
inline std::uint32_t boiler_word(link::MessageType type, std::uint8_t data_id, std::uint16_t data) {
    const std::uint32_t word = (static_cast<std::uint32_t>(type) << 28U) | (std::uint32_t{data_id} << 16U) | data;
    return link::has_good_parity(word) ? word : word | (1U << 31U);
}

}  // namespace ot3::test
