#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_topics.h"

namespace ot3::network {

/// Whether the broker had kept the message. It has no default on purpose: a piece without this mark does not compile,
/// as a kept command could start a boost (F09).
class Retained {
public:
    constexpr explicit Retained(bool is_kept) : is_kept_(is_kept) {}
    [[nodiscard]] constexpr bool is_kept() const { return is_kept_; }

private:
    bool is_kept_;
};

/// A piece of a message as the library hands it out: a long message comes in several.
struct MessagePart {
    std::string_view topic;  ///< only with the first piece
    std::string_view payload;
    std::size_t offset = 0;  ///< of this piece in the message
    std::size_t total = 0;   ///< size of the message
    Retained retained;
};

/// Puts the pieces together again. A message that is longer than the memory is left out, as one with a longer topic
/// than any of ours; so is a message of which a piece is missing.
class MessageParts {
public:
    explicit MessageParts(std::span<char> memory) : memory_(memory) {}

    /// The whole message with its last piece. Valid until the next call, and as long as the piece itself.
    [[nodiscard]] std::optional<mqtt::Received> add(const MessagePart& part);

    /// The last piece was the first one of a message that does not fit, or whose topic does not.
    [[nodiscard]] bool is_too_long() const { return is_too_long_; }

private:
    void start(const MessagePart& part);

    std::span<char> memory_;
    std::array<char, mqtt::Topic::kLongest> topic_{};
    std::size_t topic_length_ = 0;
    std::size_t length_ = 0;  // of what is there, never more than total_
    std::size_t total_ = 0;
    bool retained_ = false;
    bool is_open_ = false;  // a message has begun, and more of it is to come
    bool is_too_long_ = false;
};

}  // namespace ot3::network
