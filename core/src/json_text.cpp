#include "ot3/json_text.h"

#include <algorithm>
#include <charconv>
#include <span>
#include <system_error>

namespace ot3 {

namespace {

constexpr std::uint32_t kFirstTwoBytes = 0x80;  // code points from here on need two bytes in UTF-8, and so on
constexpr std::uint32_t kFirstThreeBytes = 0x800;
constexpr std::uint32_t kFirstFourBytes = 0x10000;
constexpr std::uint32_t kFirstHalves = 0xD800;  // two code units of UTF-16 stand for one of the characters above
constexpr std::uint32_t kSecondHalves = 0xDC00;
constexpr std::uint32_t kAfterHalves = 0xE000;
constexpr unsigned kHalfBits = 10;
constexpr std::uint32_t kHalfMask = (1U << kHalfBits) - 1;
constexpr unsigned kBitsPerByte = 6;

constexpr std::string_view kUnicode = "\\u";  // four hexadecimal digits follow
constexpr std::size_t kUnicodeLength = 6;

char leading_byte(std::uint32_t code_point, unsigned following) {
    constexpr std::array<std::uint32_t, 4> kMarks = {0x00, 0xC0, 0xE0, 0xF0};
    return static_cast<char>(std::span(kMarks)[following] | (code_point >> (kBitsPerByte * following)));
}

char following_byte(std::uint32_t code_point, unsigned position) {
    constexpr std::uint32_t kMark = 0x80;
    constexpr std::uint32_t kMask = 0x3F;
    return static_cast<char>(kMark | ((code_point >> (kBitsPerByte * position)) & kMask));
}

unsigned following_bytes(std::uint32_t code_point) {
    constexpr unsigned kMost = 3;
    if (code_point < kFirstThreeBytes) {
        return code_point < kFirstTwoBytes ? 0 : 1;
    }
    return code_point < kFirstFourBytes ? 2 : kMost;
}

/// What the letter after a backslash means, 0 if nothing.
char meaning_of(char letter) {
    constexpr std::string_view kLetters = "\"'\\/bfnrt";
    constexpr std::string_view kMeanings = "\"'\\/\b\f\n\r\t";
    const std::size_t place = kLetters.find(letter);
    return place == std::string_view::npos ? '\0' : kMeanings[place];
}

/// The number in an escape like \u00e4, nothing if there is none at the front.
std::optional<std::uint32_t> code_unit(std::string_view written) {
    constexpr int kHexadecimal = 16;
    if (!written.starts_with(kUnicode) || written.size() < kUnicodeLength) {
        return std::nullopt;
    }
    const std::string_view digits = written.substr(kUnicode.size(), kUnicodeLength - kUnicode.size());
    std::uint32_t unit = 0;
    const auto [end, error] = std::from_chars(digits.begin(), digits.end(), unit, kHexadecimal);
    return error == std::errc{} && end == digits.end() ? std::optional(unit) : std::nullopt;
}

}  // namespace

std::size_t written_length(std::string_view raw) {
    if (raw.empty() || raw.front() == '\0') {
        return 0;
    }
    if (raw.front() != '\\') {
        return 1;
    }
    if (code_unit(raw).has_value()) {
        return kUnicodeLength;
    }
    return raw.size() > 1 && meaning_of(raw[1]) != '\0' ? 2 : 0;
}

std::string_view escape_of(char character) {
    constexpr std::string_view kCharacters = "\"\\\b\f\n\r\t";
    constexpr std::string_view kEscapes = R"(\"\\\b\f\n\r\t)";
    if (character == '\0') {
        return "\\u0000";
    }
    const std::size_t place = kCharacters.find(character);
    return place == std::string_view::npos ? std::string_view() : kEscapes.substr(place * 2, 2);
}

std::optional<char> JsonCharacters::next() {
    if (waiting_next_ < waiting_size_) {
        ++waiting_next_;
        return std::span(waiting_)[waiting_next_ - 1];
    }
    while (const std::size_t length = written_length(rest_)) {
        const std::string_view written = rest_.substr(0, length);
        rest_.remove_prefix(length);
        if (length != kUnicodeLength) {
            return length == 1 ? written.front() : meaning_of(written.back());
        }
        const std::uint32_t unit = code_unit(written).value_or(0);
        if (unit >= kSecondHalves && unit < kAfterHalves) {
            return first_byte(kFirstFourBytes + (first_half_ << kHalfBits) + (unit & kHalfMask));
        }
        if (unit < kFirstHalves || unit >= kAfterHalves) {
            return first_byte(unit);
        }
        first_half_ = unit & kHalfMask;
    }
    return std::nullopt;
}

/// The first byte of a character; the others wait for the next calls.
char JsonCharacters::first_byte(std::uint32_t code_point) {
    const unsigned following = following_bytes(code_point);
    const std::span<char> waiting(waiting_);
    waiting_size_ = following;
    waiting_next_ = 0;
    for (unsigned i = 0; i < following; ++i) {
        waiting[i] = following_byte(code_point, following - 1 - i);
    }
    return leading_byte(code_point, following);
}

bool text_equals(std::string_view raw, std::string_view plain) {
    JsonCharacters characters(raw);
    const bool begins_alike =
        std::ranges::all_of(plain, [&characters](char expected) { return characters.next() == expected; });
    return begins_alike && !characters.next().has_value();
}

bool same_text(std::string_view left_raw, std::string_view right_raw) {
    JsonCharacters left(left_raw);
    JsonCharacters right(right_raw);
    std::optional<char> character = left.next();
    while (character.has_value() && character == right.next()) {
        character = left.next();
    }
    return !character.has_value() && !right.next().has_value();
}

}  // namespace ot3
