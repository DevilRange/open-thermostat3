#pragma once

#include <charconv>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

/// A small JSON reader for the test vectors. Test code only: it allocates and throws. It reads plain JSON as Python
/// writes it; of the \u escapes it knows those below 128.
namespace ot3::json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() = default;
    explicit Value(bool value) : type_(Type::Bool), number_(value ? 1.0 : 0.0) {}
    explicit Value(double value) : type_(Type::Number), number_(value) {}
    explicit Value(std::string value) : type_(Type::String), text_(std::move(value)) {}
    explicit Value(std::vector<Value> items) : type_(Type::Array), items_(std::move(items)) {}
    explicit Value(std::vector<std::pair<std::string, Value>> members)
        : type_(Type::Object), members_(std::move(members)) {}

    [[nodiscard]] Type type() const { return type_; }
    [[nodiscard]] bool is_null() const { return type_ == Type::Null; }

    /// A number, or a bool as 0 or 1.
    [[nodiscard]] double number() const {
        require(type_ == Type::Number || type_ == Type::Bool, "not a number");
        return number_;
    }
    /// Refuses fractions, values outside the type, and values above 2^53, which a double does not hold exactly.
    template <typename Integer>
    [[nodiscard]] Integer integer() const {
        using Limits = std::numeric_limits<Integer>;
        constexpr double kLargestExact = 9007199254740992.0;
        constexpr bool kWide = Limits::digits > std::numeric_limits<double>::digits;
        const double lowest = kWide && Limits::is_signed ? -kLargestExact : static_cast<double>(Limits::min());
        const double highest = kWide ? kLargestExact : static_cast<double>(Limits::max());
        const double value = number();
        require(value >= lowest && value <= highest && value == std::floor(value), "not a whole number of this size");
        return static_cast<Integer>(value);
    }
    [[nodiscard]] const std::string& text() const {
        require(type_ == Type::String, "not a string");
        return text_;
    }
    [[nodiscard]] const std::vector<Value>& items() const {
        require(type_ == Type::Array, "not an array");
        return items_;
    }
    [[nodiscard]] const std::vector<std::pair<std::string, Value>>& members() const {
        require(type_ == Type::Object, "not an object");
        return members_;
    }
    [[nodiscard]] std::size_t size() const { return items().size(); }
    [[nodiscard]] const Value& operator[](std::size_t index) const {
        require(index < items().size(), "index too large");
        return items_[index];
    }
    /// The member with this name, or null if there is none.
    [[nodiscard]] const Value* find(std::string_view name) const {
        for (const auto& [key, value] : members()) {
            if (key == name) {
                return &value;
            }
        }
        return nullptr;
    }
    [[nodiscard]] bool has(std::string_view name) const { return find(name) != nullptr; }
    [[nodiscard]] const Value& operator[](std::string_view name) const {
        const Value* value = find(name);
        require(value != nullptr, "no member " + std::string(name));
        return *value;
    }

private:
    static void require(bool condition, const std::string& problem) {
        if (!condition) {
            throw std::runtime_error("JSON: " + problem);
        }
    }

    Type type_ = Type::Null;
    double number_ = 0.0;
    std::string text_;
    std::vector<Value> items_;
    std::vector<std::pair<std::string, Value>> members_;
};

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    Value document() {
        Value value = any();
        skip_blanks();
        if (position_ != text_.size()) {
            fail("text after the end");
        }
        return value;
    }

private:
    Value any() {
        skip_blanks();
        switch (peek()) {
            case '{':
                return object();
            case '[':
                return array();
            case '"':
                return Value(string());
            case 't':
                return word("true", Value(true));
            case 'f':
                return word("false", Value(false));
            case 'n':
                return word("null", Value());
            default:
                return number();
        }
    }

    Value object() {
        std::vector<std::pair<std::string, Value>> members;
        expect('{');
        if (!follows('}')) {
            do {
                skip_blanks();
                std::string key = string();
                skip_blanks();
                expect(':');
                members.emplace_back(std::move(key), any());
            } while (follows(','));
            expect('}');
        }
        return Value(std::move(members));
    }

    Value array() {
        std::vector<Value> items;
        expect('[');
        if (!follows(']')) {
            do {
                items.push_back(any());
            } while (follows(','));
            expect(']');
        }
        return Value(std::move(items));
    }

    std::string string() {
        std::string result;
        expect('"');
        while (peek() != '"') {
            result += peek() == '\\' ? escaped() : text_[position_++];
        }
        expect('"');
        return result;
    }

    char escaped() {
        expect('\\');
        const char kind = peek();
        ++position_;
        switch (kind) {
            case 'n':
                return '\n';
            case 't':
                return '\t';
            case 'r':
                return '\r';
            case 'b':
                return '\b';
            case 'f':
                return '\f';
            case 'u':
                return ascii_code();
            case '"':
            case '\\':
            case '/':
                return kind;
            default:
                fail("unknown escape");
        }
    }

    char ascii_code() {
        constexpr std::size_t kDigits = 4;
        constexpr int kHexadecimal = 16;
        constexpr unsigned kFirstNotAscii = 128;
        unsigned code = 0;
        const std::string_view digits = text_.substr(position_, kDigits);
        const auto [rest, error] = std::from_chars(digits.begin(), digits.end(), code, kHexadecimal);
        if (digits.size() != kDigits || error != std::errc{} || rest != digits.end() || code >= kFirstNotAscii) {
            fail("escape is not supported");
        }
        position_ += kDigits;
        return static_cast<char>(code);
    }

    Value number() {
        double value = 0.0;
        const std::string_view rest_of_text = text_.substr(position_);
        const auto [rest, error] = std::from_chars(rest_of_text.begin(), rest_of_text.end(), value);
        if (error != std::errc{}) {
            fail("unexpected character");
        }
        position_ += static_cast<std::size_t>(rest - rest_of_text.begin());
        return Value(value);
    }

    Value word(std::string_view expected, Value value) {
        if (!text_.substr(position_).starts_with(expected)) {
            fail("unknown word");
        }
        position_ += expected.size();
        return value;
    }

    void skip_blanks() {
        while (position_ < text_.size() &&
               std::string_view(" \t\r\n").find(text_[position_]) != std::string_view::npos) {
            ++position_;
        }
    }

    char peek() const {
        if (position_ >= text_.size()) {
            fail("unexpected end");
        }
        return text_[position_];
    }

    void expect(char character) {
        if (peek() != character) {
            fail(std::string("expected ") + character);
        }
        ++position_;
    }

    /// Skips blanks and the character, if it comes next.
    bool follows(char character) {
        skip_blanks();
        if (peek() != character) {
            return false;
        }
        ++position_;
        return true;
    }

    [[noreturn]] void fail(const std::string& problem) const {
        throw std::runtime_error("JSON: " + problem + " at " + std::to_string(position_));
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

inline Value parse(std::string_view text) {
    return Parser(text).document();
}

inline Value load(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot open " + path);
    }
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return parse(text);
}

}  // namespace ot3::json
