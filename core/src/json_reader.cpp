#include "ot3/json_reader.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "ot3/json_number.h"
#include "ot3/json_text.h"
#include "ot3/number_text.h"

namespace ot3 {

namespace {

constexpr std::string_view kBlanks = " \t\r\n";

struct Word {
    std::string_view written;
    JsonValue meaning;
    bool slip = false;  ///< see JsonReading::SlipsAllowed
};
constexpr std::array kWords = {
    Word{.written = "true", .meaning = {.type = JsonValue::Type::Flag, .raw = "true"}},
    Word{.written = "false", .meaning = {.type = JsonValue::Type::Flag, .raw = "false"}},
    Word{.written = "null", .meaning = {.type = JsonValue::Type::Null, .raw = "null"}},
    Word{.written = "True", .meaning = {.type = JsonValue::Type::Flag, .raw = "true"}, .slip = true},
    Word{.written = "False", .meaning = {.type = JsonValue::Type::Flag, .raw = "false"}, .slip = true},
    Word{.written = "None", .meaning = {.type = JsonValue::Type::Null, .raw = "null"}, .slip = true},
};

constexpr std::array<std::string_view, 4> kWordsForMissing = {"unavailable", "unknown", "none", "nan"};

/// `lower_case`: small letters only.
bool same_ignoring_case(std::string_view text, std::string_view lower_case) {
    constexpr char kToLower = 'a' - 'A';
    return std::ranges::equal(text, lower_case, [](char written, char expected) {
        return written == expected || (written >= 'A' && written <= 'Z' && written + kToLower == expected);
    });
}

bool begins_with_quote(std::string_view text) {
    return text.starts_with('"') || text.starts_with('\'');
}

/// The word that begins with this letter, nullptr if there is none.
[[gnu::noinline]] const Word* word_with(char first_letter, bool slips_allowed) {
    const auto* const found = std::ranges::find_if(kWords, [first_letter, slips_allowed](const Word& word) {
        return word.written.front() == first_letter && (slips_allowed || !word.slip);
    });
    return found == kWords.end() ? nullptr : found;
}

/// Which characters a name without quotes may hold: digits, letters, _ and the backtick.
bool may_be_in_bare_name(char character) {
    return (character >= '0' && character <= '9') || (character >= 'A' && character <= 'Z') ||
           (character >= '_' && character <= 'z');
}

/// The name without quotes at the front, empty if there is none.
std::string_view bare_name(std::string_view text) {
    return {text.begin(), std::ranges::find_if_not(text, may_be_in_bare_name)};
}

/// The text at the front with its quotes. Empty if there is none, if it does not end or if an escape in it is none.
std::string_view quoted_text(std::string_view text) {
    std::size_t end = begins_with_quote(text) ? 1 : text.size();
    while (end < text.size() && text[end] != text.front()) {
        const std::size_t length = written_length(text.substr(end));
        end = length == 0 ? text.size() : end + length;
    }
    return end < text.size() ? text.substr(0, end + 1) : std::string_view();
}

std::string_view without_quotes(std::string_view quoted) {
    return quoted.substr(1, quoted.size() - 2);
}

}  // namespace

/// The arrays and objects around the current place, one bit each: 1 = object.
class JsonCursor::Nesting {
public:
    explicit Nesting(unsigned most) : most_(most) {}

    [[nodiscard]] bool enter(bool object) {
        if (depth_ == most_) {
            return false;
        }
        objects_ = (objects_ << 1U) | (object ? 1U : 0U);
        ++depth_;
        return true;
    }
    void leave() {
        objects_ >>= 1U;
        --depth_;
    }
    [[nodiscard]] bool empty() const { return depth_ == 0; }
    [[nodiscard]] unsigned depth() const { return depth_; }
    [[nodiscard]] bool in_object() const { return (objects_ & 1U) != 0; }
    [[nodiscard]] char closing() const { return in_object() ? '}' : ']'; }

private:
    std::uint32_t objects_ = 0;
    unsigned depth_ = 0;
    unsigned most_;
};

std::optional<bool> flag_of(const JsonValue& value) {
    if (value.type != JsonValue::Type::Flag) {
        return std::nullopt;
    }
    return value.raw == "true";
}

std::optional<std::int64_t> whole_of(const JsonValue& value) {
    if (value.type != JsonValue::Type::Number) {
        return std::nullopt;
    }
    const std::optional<JsonNumber> number = read_json_number(value.raw);
    return number.has_value() && number->whole ? std::optional(number->integer) : std::nullopt;
}

std::optional<float> any_number_of(const JsonValue& value) {
    if (value.type != JsonValue::Type::Number) {
        return std::nullopt;
    }
    const std::optional<JsonNumber> number = read_json_number(value.raw);
    return number.has_value() ? std::optional(number->value) : std::nullopt;
}

std::optional<float> number_of(const JsonValue& value) {
    const std::optional<float> number = any_number_of(value);
    return number.has_value() && std::isfinite(*number) ? number : std::nullopt;
}

std::optional<float> number_in_text(const JsonValue& value) {
    constexpr std::size_t kLongestNumber = 64;  // longer texts are no numbers
    std::array<char, kLongestNumber> characters{};
    const std::optional<std::size_t> length = decode_text(value, characters);
    return length.has_value() ? control::parse_number({characters.data(), *length}) : std::nullopt;
}

bool JsonCursor::take(char expected) {
    skip_blanks();
    if (!rest_.starts_with(expected)) {
        return false;
    }
    rest_.remove_prefix(1);
    return true;
}

void JsonCursor::skip_blanks() {
    rest_.remove_prefix(std::min(rest_.find_first_not_of(kBlanks), rest_.size()));
}

std::optional<std::string_view> JsonCursor::name() {
    skip_blanks();
    const bool quoted = begins_with_quote(rest_);
    const std::string_view written = quoted ? quoted_text(rest_) : bare_name(rest_);
    rest_.remove_prefix(written.size());
    if (written.empty() || !take(':')) {
        return std::nullopt;
    }
    return quoted ? without_quotes(written) : written;
}

JsonValue JsonCursor::value() {
    if (!container_next()) {
        return simple_value();
    }
    const std::string_view start = rest_;
    container();
    return {
        .type = start.front() == '{' ? JsonValue::Type::Object : JsonValue::Type::Array,
        .raw = start.substr(0, start.size() - rest_.size()),
    };
}

JsonValue JsonCursor::value_of_outer_member() {
    return skip_missing_value() ? JsonValue{} : value();
}

/// True if there is no value where one should be, or a word that says so. What follows is checked by the caller.
[[gnu::noinline]] bool JsonCursor::skip_missing_value() {
    if (reading_ != JsonReading::MissingValuesAllowed) {
        return false;
    }
    skip_blanks();
    const std::string_view next_word = rest_.substr(0, rest_.find_first_of(" \t\r\n,}"));
    const bool missing =
        next_word.empty() || std::ranges::any_of(kWordsForMissing, [next_word](std::string_view known) {
            return same_ignoring_case(next_word, known);
        });
    rest_.remove_prefix(missing ? next_word.size() : 0);
    return missing;
}

bool JsonCursor::another_follows(char closing) {
    if (!take(',')) {
        return false;
    }
    skip_blanks();
    return reading_ == JsonReading::AsTheOriginal || !rest_.starts_with(closing);
}

bool JsonCursor::container_next() {
    skip_blanks();
    return rest_.starts_with('{') || rest_.starts_with('[');
}

/// Skips a value that has no others inside.
JsonValue JsonCursor::simple_value() {
    if (begins_with_quote(rest_)) {
        return text();
    }
    const char first = rest_.empty() ? '\0' : rest_.front();
    const Word* const known = word_with(first, reading_ != JsonReading::AsTheOriginal);
    return known == nullptr ? number() : word(known->written, known->meaning);
}

/// The first letter decides the value, as in the original's library: a word that is cut off counts, then the reading
/// ends.
[[gnu::noinline]] JsonValue JsonCursor::word(std::string_view expected, const JsonValue& meaning) {
    const auto difference = std::ranges::mismatch(expected, rest_);
    broken_ = difference.in1 != expected.end();
    rest_ = {difference.in2, rest_.end()};
    return meaning;
}

/// `length` characters of the broken value belong to what was read. So an array in which it stands does not look empty
/// when it is read again: the original writes [null] for it.
JsonValue JsonCursor::broken_value(std::size_t length) {
    broken_ = true;
    broken_length_ = std::min(rest_.size(), length);
    rest_.remove_prefix(broken_length_);
    return {};
}

[[gnu::noinline]] JsonValue JsonCursor::text() {
    const std::string_view quoted = quoted_text(rest_);
    if (quoted.empty()) {
        return broken_value(1);
    }
    rest_.remove_prefix(quoted.size());
    return {.type = JsonValue::Type::Text, .raw = without_quotes(quoted)};
}

[[gnu::noinline]] JsonValue JsonCursor::number() {
    const std::string_view written = rest_.substr(0, rest_.find_first_not_of("+-.0123456789eE"));
    if (!read_json_number(written).has_value()) {
        return broken_value(std::max<std::size_t>(written.size(), 1));
    }
    rest_.remove_prefix(written.size());
    return {.type = JsonValue::Type::Number, .raw = written};
}

/// Skips an array or object with everything in it. A loop with its own small memory instead of recursion.
void JsonCursor::container() {
    Nesting around(kDeepest - depth_);
    bool unbroken = enter_or_skip(around);
    while (unbroken && !around.empty()) {
        unbroken = enter_or_skip(around);
    }
    broken_ = !unbroken;
}

/// Enters an array or object that is not empty, or skips a value and what ends with it. False at a break.
bool JsonCursor::enter_or_skip(Nesting& around) {
    if (around.in_object() && !name().has_value()) {
        return false;
    }
    const bool in_outer_object = around.in_object() && depth_ + around.depth() == 1;
    if (in_outer_object && skip_missing_value()) {
        return leave_finished(around);
    }
    if (!container_next()) {
        static_cast<void>(simple_value());  // only skipped here
        return !broken_ && leave_finished(around);
    }
    const bool object = rest_.front() == '{';
    rest_.remove_prefix(1);
    if (!around.enter(object)) {
        return false;
    }
    if (!take(around.closing())) {
        return true;
    }
    around.leave();
    return leave_finished(around);
}

/// After a value: skips the comma, or the ends of everything that ends with this value. False at a break.
bool JsonCursor::leave_finished(Nesting& around) {
    while (!around.empty() && !another_follows(around.closing())) {
        if (!take(around.closing())) {
            return false;
        }
        around.leave();
    }
    return true;
}

std::optional<JsonMember> JsonMembers::next() {
    const std::optional<std::string_view> name = more_ ? cursor_.name() : std::nullopt;
    if (!name.has_value()) {
        more_ = false;
        return std::nullopt;
    }
    const JsonValue value = cursor_.value_of_outer_member();
    more_ = !cursor_.broken() && cursor_.another_follows('}');
    return JsonMember{.name = *name, .value = value};
}

std::optional<JsonValue> JsonItems::next() {
    if (!more_) {
        return std::nullopt;
    }
    const JsonValue value = cursor_.value();
    more_ = !cursor_.broken() && cursor_.another_follows(']');
    return cursor_.broken() ? std::nullopt : std::optional(value);
}

JsonValue find_member(const JsonBody& body, std::string_view name) {
    JsonValue found;
    JsonMembers members(body.text, body.reading);
    while (const std::optional<JsonMember> member = members.next()) {
        if (text_equals(member->name, name)) {
            found = member->value;
        }
    }
    return found;
}

bool is_json(std::string_view text, JsonReading reading) {
    return !json_break({text, reading}).has_value();
}

std::optional<std::size_t> json_break(const JsonBody& body) {
    JsonCursor cursor(body.text, body.reading);
    static_cast<void>(cursor.value());  // only whether it is complete counts here
    return cursor.broken() ? std::optional(body.text.size() - cursor.length_from_break() + 1) : std::nullopt;
}

std::optional<std::size_t> decode_text(const JsonValue& value, std::span<char> target) {
    if (value.type != JsonValue::Type::Text) {
        return std::nullopt;
    }
    JsonCharacters characters(value.raw);
    std::size_t length = 0;
    while (const std::optional<char> character = characters.next()) {
        if (length == target.size()) {
            return std::nullopt;
        }
        target[length] = *character;
        ++length;
    }
    return length;
}

}  // namespace ot3
