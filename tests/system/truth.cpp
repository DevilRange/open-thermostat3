#include "truth.h"

namespace ot3::sim {

void SourceWatch::arrived(std::int64_t now_ms, const Reading& reading) {
    has_value_ = true;
    value_c_ = static_cast<double>(reading.value_c);
    last_ms_ = now_ms;
    if (reading.is_wrong) {
        good_since_ms_ = -1;
    } else if (good_since_ms_ < 0) {
        good_since_ms_ = now_ms;
    }
}

void SourceWatch::update(std::int64_t now_ms, std::int64_t allowed_gap_ms) {
    if (now_ms - last_ms_ > allowed_gap_ms) {
        good_since_ms_ = -1;
    }
}

SourceTruth SourceWatch::truth(std::int64_t now_ms) const {
    return {.has_value = has_value_,
            .value_c = value_c_,
            .good_ms = good_since_ms_ < 0 ? 0 : now_ms - good_since_ms_,
            .silent_ms = now_ms - last_ms_};
}

}  // namespace ot3::sim
