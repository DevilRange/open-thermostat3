#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/json_reader.h"

namespace ot3::mqtt {

/// Writes one message into memory of the caller. A message that does not fit is never handed out in part: from the
/// first piece without room on it counts as too long.
class TextWriter {
public:
    explicit TextWriter(std::span<char> target) : target_(target) {}

    void put(std::string_view piece);
    void put(char character);
    void put_whole(std::int64_t number);
    /// Writes a complete JSON value that is not a text, without the blanks between its parts.
    void put_compact(const JsonValue& value);

    /// The message, or nothing if it was too long.
    [[nodiscard]] std::optional<std::string_view> text() const;

private:
    std::span<char> target_;
    std::size_t length_ = 0;
    bool too_long_ = false;
};

/// Writes one JSON value, mostly an object: puts the commas, and escapes texts. The caller closes what it opens.
class JsonWriter {
public:
    explicit JsonWriter(std::span<char> target) : out_(target) {}

    void open(char bracket);
    void close(char bracket);
    /// The name of a member. Its value has to follow.
    JsonWriter& name(std::string_view name);
    JsonWriter& joined_name(std::string_view first, std::string_view second);

    void text(std::string_view value);
    void joined_text(std::string_view first, std::string_view second, std::string_view third, std::string_view fourth);
    void whole(std::int64_t value);
    /// `null` if it is not finite.
    void number(float value);
    /// A text with one decimal, rounded as "%.1f" does. `null` if it is not a number or beyond any measured value.
    void tenths_text(float value);
    void flag(bool value);
    void null();
    /// A value from other JSON text that is not a text itself.
    void copy(const JsonValue& value);

    /// The JSON text, or nothing if it was too long.
    [[nodiscard]] std::optional<std::string_view> result() const { return out_.text(); }

private:
    void begin_value();
    void escaped(std::string_view part);
    void escaped(char character);

    TextWriter out_;
    bool comma_is_due_ = false;
};

}  // namespace ot3::mqtt
