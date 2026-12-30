#pragma once

#include <atomic>

namespace ot3::board {

/// Takes a wish that another task has set: true if it was set, and it is not any more. The same as `exchange(false)`,
/// which would bring 187 bytes more into the internal memory: this operation lies there anyway, for ESP-IDF.
[[nodiscard]] inline bool take(std::atomic<bool>& flag) {
    bool expected = true;
    return flag.compare_exchange_strong(expected, false);
}

}  // namespace ot3::board
