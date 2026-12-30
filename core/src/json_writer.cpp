#include "ot3/json_writer.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <limits>
#include <string_view>

#include "ot3/json_number.h"
#include "ot3/json_text.h"

namespace ot3 {

namespace {

constexpr std::size_t kLongestNumber = 20;  // -9223372036854775808

/// In one object. Every name is compared with all others, and that must not take long.
constexpr unsigned kMostNames = 64;

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

/// Characters in memory of a fixed size.
class Output {
public:
    explicit Output(std::span<char> target) : target_(target) {}

    void put(char character) {
        if (length_ == target_.size()) {
            full_ = true;
            return;
        }
        target_[length_] = character;
        ++length_;
    }

    void put(std::string_view characters) {
        for (const char character : characters) {
            put(character);
        }
    }

    /// As if there were not enough room.
    void give_up() { full_ = true; }

    [[nodiscard]] bool full() const { return full_; }
    /// Nothing if there was not enough room.
    [[nodiscard]] std::optional<std::size_t> length() const { return full_ ? std::nullopt : std::optional(length_); }

private:
    std::span<char> target_;
    std::size_t length_ = 0;
    bool full_ = false;
};

[[gnu::noinline]] void put_text(std::string_view raw, Output& output) {
    output.put('"');
    JsonCharacters characters(raw);
    while (const std::optional<char> character = characters.next()) {
        const std::string_view escape = escape_of(*character);
        if (escape.empty()) {
            output.put(*character);
        } else {
            output.put(escape);
        }
    }
    output.put('"');
}

[[gnu::noinline]] void put_whole(std::int64_t number, Output& output) {
    std::array<char, kLongestNumber> digits{};
    const char* const end = std::to_chars(digits.begin(), digits.end(), number).ptr;
    output.put(std::string_view(digits.data(), end));
}

[[gnu::noinline]] void put_number(std::string_view raw, Output& output) {
    const JsonNumber number = read_json_number(raw).value_or(JsonNumber{});
    if (number.whole) {
        put_whole(number.integer, output);
    } else {
        control::NumberBuffer digits{};
        output.put(write_json_number(number, digits));
    }
}

/// Goes through a value without recursion: it remembers for every array and object around the current place where that
/// one begins and where the reading goes on.
class Rewriter {
public:
    Rewriter(std::string_view text, JsonReading reading, std::span<char> target)
        : text_(text), output_(target), reading_(reading) {}

    [[nodiscard, gnu::noinline]] std::optional<std::size_t> write(const JsonValue& value) {
        put_value(value);
        while (open_ > 0 && !output_.full()) {
            Level& level = std::span(levels_)[open_ - 1];
            JsonMember member;
            if (next_member(level, member)) {
                put_member(member, level);
            } else {
                output_.put(level.object ? '}' : ']');
                --open_;
            }
        }
        return output_.length();
    }

private:
    struct Level {
        std::uint16_t begin = 0;
        std::uint16_t next = 0;
        bool object = false;
        bool empty = true;  ///< nothing written yet
    };

    [[nodiscard]] std::uint16_t place_of(std::string_view rest) const {
        return static_cast<std::uint16_t>(text_.size() - rest.size());
    }

    /// Writes a simple value; of an array or object only the beginning.
    [[gnu::noinline]] void put_value(const JsonValue& value) {
        switch (value.type) {
            case JsonValue::Type::Text:
                put_text(value.raw, output_);
                return;
            case JsonValue::Type::Number:
                put_number(value.raw, output_);
                return;
            case JsonValue::Type::Array:
            case JsonValue::Type::Object:
                enter(value);
                return;
            case JsonValue::Type::Null:
            case JsonValue::Type::Flag:
                break;
        }
        output_.put(value.raw);
    }

    void enter(const JsonValue& value) {
        const std::string_view from_here(value.raw.begin(), text_.end());
        const std::uint16_t begin = place_of(from_here);
        const bool object = value.type == JsonValue::Type::Object;
        const std::span<Level> levels(levels_);
        levels[open_] = {.begin = begin, .next = begin, .object = object};
        ++open_;
        output_.put(object ? '{' : '[');
    }

    void put_member(const JsonMember& member, Level& level) {
        if (!level.empty) {
            output_.put(',');
        }
        level.empty = false;
        if (level.object) {
            put_text(member.name, output_);
            output_.put(':');
        }
        put_value(member.value);
    }

    /// The next item, or the next member whose name was not there before, with its last value. False if there is none.
    [[gnu::noinline]] bool next_member(Level& level, JsonMember& member) {
        bool found = read_member(level, member);
        while (found && level.object && !take_last_value(level, member)) {
            found = read_member(level, member);
        }
        return found;
    }

    /// Reads the next member or item, whose name is empty. False at the end and at a break; a value that is broken
    /// itself is null.
    [[gnu::noinline]] bool read_member(Level& level, JsonMember& member) const {
        JsonCursor cursor(text_.substr(level.next), reading_, open_);
        if (!begin_member(level, cursor, member.name)) {
            return false;
        }
        member.value = cursor.value();
        level.next = place_of(cursor.broken() ? std::string_view() : cursor.rest());
        return true;
    }

    /// Skips what stands before the value and reads the name in an object. False if no value follows.
    [[gnu::noinline]] static bool begin_member(const Level& level, JsonCursor& cursor, std::string_view& name) {
        const bool first = level.next == level.begin;
        const bool begins =
            first ? cursor.take(level.object ? '{' : '[') : cursor.another_follows(level.object ? '}' : ']');
        if (!begins) {
            return false;
        }
        if (!level.object) {
            return !first || (!cursor.take(']') && !cursor.rest().empty());
        }
        const std::optional<std::string_view> found = cursor.name();
        name = found.value_or(std::string_view());
        return found.has_value();
    }

    /// Gives the member the last value of its name in this object. False if the name was there before. The time grows
    /// with the number of names, see kMostNames.
    [[gnu::noinline]] bool take_last_value(const Level& level, JsonMember& member) {
        JsonMembers members(text_.substr(level.begin), reading_);
        bool before = true;
        unsigned names = 0;
        while (const std::optional<JsonMember> other = members.next()) {
            ++names;
            if (names > kMostNames) {
                output_.give_up();
                return true;
            }
            const bool itself = other->name.begin() == member.name.begin();
            if (before && !itself && same_text(other->name, member.name)) {
                return false;
            }
            before = before && !itself;
            if (!before && same_text(other->name, member.name)) {
                member.value = other->value;
            }
        }
        return true;
    }

    std::string_view text_;
    Output output_;
    /// The reader ends at the beginning of an array or object that is too deep, so one more than the deepest is seen.
    std::array<Level, JsonCursor::kDeepest + 1> levels_{};
    JsonReading reading_;
    unsigned open_ = 0;
};

}  // namespace

std::optional<std::size_t> write_compact(const JsonValue& value, std::span<char> target, JsonReading reading) {
    if (value.raw.size() > std::numeric_limits<std::uint16_t>::max()) {
        return std::nullopt;
    }
    // A value may be missing only in the object that was sent, not in this one inside it.
    const bool original = reading == JsonReading::AsTheOriginal;
    return Rewriter(value.raw, original ? reading : JsonReading::SlipsAllowed, target).write(value);
}

}  // namespace ot3
