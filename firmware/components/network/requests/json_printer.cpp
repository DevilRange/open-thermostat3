#include "json_printer.h"

#include <array>
#include <charconv>

#include "ot3/json_number.h"

namespace ot3::network {

void JsonPrinter::open_object() {
    if (level_ != 0) {
        begin_line();
    }
    open('{');
}

void JsonPrinter::open_object(std::string_view name) {
    begin_member(name);
    open('{');
}

void JsonPrinter::open_list() {
    open('[');
}
void JsonPrinter::open_list(std::string_view name) {
    begin_member(name);
    open('[');
}

void JsonPrinter::number(std::string_view name, float value) {
    control::NumberBuffer digits{};
    begin_member(name);
    put(write_json_number(value, digits));
}

void JsonPrinter::whole(std::string_view name, std::int64_t value) {
    constexpr std::size_t kLongestNumber = 20;
    std::array<char, kLongestNumber> digits{};
    const char* const end = std::to_chars(digits.begin(), digits.end(), value).ptr;
    begin_member(name);
    put(std::string_view(digits.data(), end));
}

void JsonPrinter::whole_if_known(std::string_view name, const std::optional<std::int64_t>& value) {
    if (value.has_value()) {
        whole(name, *value);
    } else {
        begin_member(name);
        put("null");
    }
}

void JsonPrinter::flag(std::string_view name, bool value) {
    begin_member(name);
    put(value ? "true" : "false");
}

void JsonPrinter::text(std::string_view name, std::string_view value) {
    begin_member(name);
    put('"');
    put_escaped(value);
    put('"');
}

void JsonPrinter::text(std::string_view value) {
    begin_line();
    put('"');
    put_escaped(value);
    put('"');
}

std::optional<std::string_view> JsonPrinter::result() const {
    return too_long_ ? std::nullopt : std::optional(std::string_view(target_.data(), length_));
}

void JsonPrinter::begin_line() {
    put(is_empty_ ? "\r\n" : ",\r\n");
    for (unsigned i = 0; i < level_; ++i) {
        put("  ");
    }
    is_empty_ = false;
}

void JsonPrinter::begin_member(std::string_view name) {
    begin_line();
    put('"');
    put(name);  // only names of ours, which need no escape
    put("\": ");
}

void JsonPrinter::open(char bracket) {
    put(bracket);
    ++level_;
    is_empty_ = true;
}

void JsonPrinter::close(char bracket) {
    --level_;
    if (!is_empty_) {
        is_empty_ = true;  // the line of the bracket follows no comma
        begin_line();
    }
    put(bracket);
    is_empty_ = false;
}

void JsonPrinter::put(std::string_view piece) {
    too_long_ = too_long_ || piece.size() > target_.size() - length_;
    if (too_long_) {
        return;
    }
    for (const char character : piece) {
        target_[length_] = character;
        ++length_;
    }
}

/// Control characters too, which the original sends as they are: a browser refuses the whole answer for one of them.
void JsonPrinter::put_escaped(std::string_view text) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    constexpr unsigned kFirstPlain = 0x20;
    constexpr unsigned kDigitBits = 4;
    constexpr unsigned kDigitMask = 0xF;
    for (const char character : text) {
        const auto code = static_cast<unsigned char>(character);
        if (code < kFirstPlain) {
            put("\\u00");
            put(kDigits[code >> kDigitBits]);
            put(kDigits[code & kDigitMask]);
            continue;
        }
        if (character == '"' || character == '\\') {
            put('\\');
        }
        put(character);
    }
}

}  // namespace ot3::network
