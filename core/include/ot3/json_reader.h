#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

/// Reads JSON in place, without a copy. It takes what the original takes (spec 03c, 4.1), which is more than JSON
/// allows: texts and names in single quotes and names without quotes, {mode:'boost'}, the way in which Home Assistant
/// templates and Python print a dictionary. Where the text is broken the reading ends, and what came before counts.
namespace ot3 {

/// What is taken besides that (B42, design decision 32). Each one includes those before it.
enum class JsonReading : std::uint8_t {
    AsTheOriginal,
    SlipsAllowed,          ///< one comma after the last member or item; Python's True, False and None
    MissingValuesAllowed,  ///< for a member of the outer object nothing at all, or a word with which Home Assistant
                           ///< prints a value it does not have (unavailable, unknown, none, nan): null
};

/// An object, and how it is read. Always name both: the compiler refuses a body without the way of reading.
struct JsonBody {
    std::string_view text;
    // cppcheck-suppress uninitMemberVarNoCtor  ; without a default on purpose, see above
    JsonReading reading;
};

/// A value inside JSON text. It points into that text, nothing is copied.
struct JsonValue {
    enum class Type : std::uint8_t { Null, Flag, Number, Text, Array, Object };
    Type type = Type::Null;
    std::string_view raw = "null";  ///< as written; of a text what stands between the quotes, escapes still in it
};

/// The value if it is of this type, otherwise nothing.
[[nodiscard]] std::optional<bool> flag_of(const JsonValue& value);
/// Only numbers written without fraction and exponent.
[[nodiscard]] std::optional<std::int64_t> whole_of(const JsonValue& value);
/// Every number; infinite if it is beyond the range of a float.
[[nodiscard]] std::optional<float> any_number_of(const JsonValue& value);
/// Every finite number.
[[nodiscard]] std::optional<float> number_of(const JsonValue& value);

/// The number in a text ("21.5"), as MQTT and `/api/set` read it, see control::parse_number. Nothing if the value is no
/// text or holds no number.
[[nodiscard]] std::optional<float> number_in_text(const JsonValue& value);

/// Writes the text into `target` and returns its length. Nothing if the value is not a text or too long.
[[nodiscard]] std::optional<std::size_t> decode_text(const JsonValue& value, std::span<char> target);

/// Reads values from the front of a text.
class JsonCursor {
public:
    /// Arrays and objects may be nested this deep, the outermost one included.
    static constexpr unsigned kDeepest = 10;

    /// `depth`: how many arrays and objects are around the text.
    JsonCursor(std::string_view text, JsonReading reading, unsigned depth = 0)
        : rest_(text), depth_(std::min(depth, kDeepest)), reading_(reading) {}

    /// Skips blanks, and the character if it comes next.
    bool take(char expected);
    /// Skips blanks, the name of a member and the colon. Returns the name, escapes still in it.
    [[nodiscard]] std::optional<std::string_view> name();
    /// Skips blanks and one value. If it is broken: null, or of an array or object what stands before the break.
    [[nodiscard]] JsonValue value();
    /// The same for a member of the outer object, where a value may be missing.
    [[nodiscard]] JsonValue value_of_outer_member();
    /// Skips the comma after a member or item. False if there is none, or if it is an allowed one before the end.
    [[nodiscard]] bool another_follows(char closing);

    /// True after a broken value. Nothing can be read any more.
    [[nodiscard]] bool broken() const { return broken_; }
    /// What has not been read yet.
    [[nodiscard]] std::string_view rest() const { return rest_; }
    /// After a broken value: how much of the text there is from the break on.
    [[nodiscard]] std::size_t length_from_break() const { return rest_.size() + broken_length_; }

private:
    class Nesting;

    void skip_blanks();
    [[nodiscard]] bool container_next();
    [[nodiscard]] JsonValue simple_value();
    [[nodiscard]] JsonValue word(std::string_view expected, const JsonValue& meaning);
    [[nodiscard]] bool skip_missing_value();
    [[nodiscard]] JsonValue broken_value(std::size_t length);
    [[nodiscard]] JsonValue text();
    [[nodiscard]] JsonValue number();
    void container();
    [[nodiscard]] bool enter_or_skip(Nesting& around);
    [[nodiscard]] bool leave_finished(Nesting& around);

    std::string_view rest_;
    unsigned depth_;
    JsonReading reading_;
    bool broken_ = false;
    std::size_t broken_length_ = 0;  ///< see broken_value()
};

struct JsonMember {
    std::string_view name;  ///< escapes still in it: compare with text_equals
    JsonValue value;
};

/// The members of an object in their order, up to a break.
class JsonMembers {
public:
    JsonMembers(std::string_view object, JsonReading reading) : cursor_(object, reading, 1), more_(cursor_.take('{')) {}

    [[nodiscard]] std::optional<JsonMember> next();

private:
    JsonCursor cursor_;
    bool more_;
};

/// The items of an array in their order, up to a break.
class JsonItems {
public:
    JsonItems(std::string_view array, JsonReading reading) : cursor_(array, reading, 1), more_(cursor_.take('[')) {}

    [[nodiscard]] std::optional<JsonValue> next();

private:
    JsonCursor cursor_;
    bool more_;
};

/// The member with this name, the last one if there are several; Null if there is none.
[[nodiscard]] JsonValue find_member(const JsonBody& body, std::string_view name);

/// True if the text begins with one complete value. What follows it does not matter, as in the original.
[[nodiscard]] bool is_json(std::string_view text, JsonReading reading);

/// Where the text is broken: the number of the first byte that does not fit, counted from 1. If only the end is
/// missing, that is the byte after the last one. Nothing if the text begins with one complete value.
[[nodiscard]] std::optional<std::size_t> json_break(const JsonBody& body);

}  // namespace ot3
