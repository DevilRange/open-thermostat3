#include "ot3/mqtt_text.h"

#include <array>
#include <charconv>
#include <cmath>

#include "ot3/json_number.h"
#include "ot3/json_writer.h"

namespace ot3::mqtt {

void TextWriter::put(std::string_view piece) {
    too_long_ = too_long_ || piece.size() > target_.size() - length_;
    if (too_long_) {
        return;
    }
    for (const char character : piece) {
        target_[length_] = character;
        ++length_;
    }
}

void TextWriter::put(char character) {
    put(std::string_view(&character, 1));
}

void TextWriter::put_whole(std::int64_t number) {
    constexpr std::size_t kLongestNumber = 20;
    std::array<char, kLongestNumber> digits{};
    const char* const end = std::to_chars(digits.begin(), digits.end(), number).ptr;
    put(std::string_view(digits.data(), end));
}

void TextWriter::put_compact(const JsonValue& value) {
    const std::optional<std::size_t> length =
        write_compact(value, target_.subspan(length_), JsonReading::AsTheOriginal);
    too_long_ = too_long_ || !length.has_value();
    length_ += length.value_or(0);
}

std::optional<std::string_view> TextWriter::text() const {
    return too_long_ ? std::nullopt : std::optional(std::string_view(target_.data(), length_));
}

void JsonWriter::open(char bracket) {
    begin_value();
    out_.put(bracket);
    comma_is_due_ = false;
}

void JsonWriter::close(char bracket) {
    out_.put(bracket);
    comma_is_due_ = true;
}

JsonWriter& JsonWriter::name(std::string_view name) {
    return joined_name(name, "");
}

JsonWriter& JsonWriter::joined_name(std::string_view first, std::string_view second) {
    joined_text(first, second, "", "");
    out_.put(':');
    comma_is_due_ = false;
    return *this;
}

void JsonWriter::text(std::string_view value) {
    joined_text(value, "", "", "");
}

void JsonWriter::joined_text(std::string_view first, std::string_view second, std::string_view third,
                             std::string_view fourth) {
    begin_value();
    out_.put('"');
    escaped(first);
    escaped(second);
    escaped(third);
    escaped(fourth);
    out_.put('"');
}

void JsonWriter::whole(std::int64_t value) {
    begin_value();
    out_.put_whole(value);
}

void JsonWriter::number(float value) {
    control::NumberBuffer digits{};
    begin_value();
    out_.put(write_json_number(value, digits));
}

// control::write_fixed takes only sizes up to a million.
void JsonWriter::tenths_text(float value) {
    constexpr double kLargest = 1e15;
    constexpr std::int64_t kTenths = 10;
    const double size = std::fabs(static_cast<double>(value));
    if (std::isnan(size) || size > kLargest) {
        null();
        return;
    }
    // The product is exact, so this rounds like "%.1f": to the nearest, halves to the even digit.
    const auto scaled = static_cast<std::int64_t>(std::nearbyint(size * static_cast<double>(kTenths)));
    begin_value();
    out_.put(std::signbit(value) ? "\"-" : "\"");
    out_.put_whole(scaled / kTenths);
    out_.put('.');
    out_.put_whole(scaled % kTenths);
    out_.put('"');
}

void JsonWriter::flag(bool value) {
    begin_value();
    out_.put(value ? "true" : "false");
}

void JsonWriter::null() {
    begin_value();
    out_.put("null");
}

void JsonWriter::copy(const JsonValue& value) {
    begin_value();
    out_.put_compact(value);
}

void JsonWriter::escaped(std::string_view part) {
    for (const char character : part) {
        escaped(character);
    }
}

void JsonWriter::escaped(char character) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    constexpr unsigned kFirstPlain = 0x20;  // below it are the control characters
    constexpr unsigned kDigitBits = 4;
    constexpr unsigned kDigitMask = 0xF;
    const auto code = static_cast<unsigned char>(character);
    if (code < kFirstPlain) {
        out_.put("\\u00");
        out_.put(kDigits[code >> kDigitBits]);
        out_.put(kDigits[code & kDigitMask]);
        return;
    }
    if (character == '"' || character == '\\') {
        out_.put('\\');
    }
    out_.put(character);
}

void JsonWriter::begin_value() {
    if (comma_is_due_) {
        out_.put(',');
    }
    comma_is_due_ = true;
}

}  // namespace ot3::mqtt
