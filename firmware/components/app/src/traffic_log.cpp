#include "traffic_log.h"

#include <algorithm>

namespace ot3::app {

TrafficLog::TrafficLog(Memory& memory)
    : memory_(memory),
      arriving_(xQueueCreateStatic(mqtt::kMostLogEntries, sizeof(link::TrafficEntry), memory.arriving.data(),
                                   &queue_control_)) {
    memory_.kept.fill({});
}

void TrafficLog::add(const link::TrafficEntry& entry) {
    if (!collects_ || xQueueSend(arriving_, &entry, 0) == pdTRUE) {
        return;
    }
    link::TrafficEntry oldest;
    static_cast<void>(xQueueReceive(arriving_, &oldest, 0));
    static_cast<void>(xQueueSend(arriving_, &entry, 0));  // has room now, because nobody else adds words
}

std::span<const link::TrafficEntry> TrafficLog::waiting() {
    link::TrafficEntry entry;
    while (xQueueReceive(arriving_, &entry, 0) == pdTRUE) {
        if (kept_ == memory_.kept.size()) {
            drop(1);
        }
        memory_.kept.at(kept_) = entry;
        ++kept_;
    }
    return std::span(memory_.kept).first(kept_);
}

void TrafficLog::drop(std::size_t count) {
    const std::span<link::TrafficEntry> kept = std::span(memory_.kept).first(kept_);
    const std::span<link::TrafficEntry> rest = kept.subspan(std::min(count, kept_));
    std::ranges::copy(rest, kept.begin());
    kept_ = rest.size();
}

}  // namespace ot3::app
