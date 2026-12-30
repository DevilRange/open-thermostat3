#include "message_parts.h"

namespace ot3::network {

void MessageParts::start(const MessagePart& part) {
    is_open_ = !is_too_long_;
    if (is_open_) {
        topic_length_ = part.topic.copy(topic_.data(), topic_.size());
        length_ = 0;
        total_ = part.total;
        retained_ = part.retained.is_kept();
    }
}

std::optional<mqtt::Received> MessageParts::add(const MessagePart& part) {
    is_too_long_ = part.offset == 0 && (part.total > memory_.size() || part.topic.size() > topic_.size());
    if (part.offset == 0) {
        start(part);
    }
    if (!is_open_ || part.offset != length_ || part.payload.size() > total_ - length_) {
        is_open_ = false;
        return std::nullopt;
    }
    length_ += part.payload.copy(memory_.subspan(length_).data(), part.payload.size());
    if (length_ < total_) {
        return std::nullopt;
    }
    is_open_ = false;
    return mqtt::Received{
        .topic = {topic_.data(), topic_length_},
        .payload = {memory_.data(), length_},
        .retained = retained_,
    };
}

}  // namespace ot3::network
