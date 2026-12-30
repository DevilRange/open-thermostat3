#include "json.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace ot3::screen_test {

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : rest_(text) {}

    Json document() {
        Json value = element();
        skip_space();
        require(rest_.empty(), "text after the end");
        return value;
    }

private:
    static void require(bool condition, const char* what) {
        if (!condition) {
            throw std::runtime_error(std::string("JSON: ") + what);
        }
    }

    void skip_space() {
        const std::size_t start = rest_.find_first_not_of(" \t\r\n");
        rest_.remove_prefix(start == std::string_view::npos ? rest_.size() : start);
    }

    [[nodiscard]] bool take(std::string_view token) {
        skip_space();
        if (!rest_.starts_with(token)) {
            return false;
        }
        rest_.remove_prefix(token.size());
        return true;
    }

    [[nodiscard]] char next() {
        require(!rest_.empty(), "text without an end");
        const char c = rest_.front();
        rest_.remove_prefix(1);
        return c;
    }

    Json element() {
        Json value;
        if (take("{")) {
            value.value_ = members();
        } else if (take("[")) {
            value.value_ = list();
        } else if (take("\"")) {
            value.value_ = text();
        } else if (take("true")) {
            value.value_ = true;
        } else if (take("false")) {
            value.value_ = false;
        } else if (!take("null")) {
            value.value_ = number();
        }
        return value;
    }

    Json::Members members() {
        Json::Members result;
        if (take("}")) {
            return result;
        }
        do {
            require(take("\""), "member name expected");
            std::string name = text();
            require(take(":"), "colon expected");
            result.insert_or_assign(std::move(name), element());
        } while (take(","));
        require(take("}"), "end of object expected");
        return result;
    }

    Json::List list() {
        Json::List result;
        if (take("]")) {
            return result;
        }
        do {
            result.push_back(element());
        } while (take(","));
        require(take("]"), "end of list expected");
        return result;
    }

    std::string text() {
        std::string result;
        for (char c = next(); c != '"'; c = next()) {
            if (c == '\\') {
                append_escaped(result);
            } else {
                result += c;
            }
        }
        return result;
    }

    void append_escaped(std::string& result) {
        constexpr std::string_view kNames = "\"\\/bfnrt";
        constexpr std::string_view kMeanings = "\"\\/\b\f\n\r\t";
        constexpr std::size_t kDigits = 4;
        const char c = next();
        const std::size_t known = kNames.find(c);
        if (known != std::string_view::npos) {
            result += kMeanings[known];
            return;
        }
        require(c == 'u' && rest_.size() >= kDigits, "unknown escape");
        std::uint32_t code = 0;
        const auto parsed = std::from_chars(rest_.data(), rest_.data() + kDigits, code, 16);
        require(parsed.ptr == rest_.data() + kDigits, "four hexadecimal digits expected");
        require(code < 0xD800 || code > 0xDFFF, "characters beyond U+FFFF are not supported");
        rest_.remove_prefix(kDigits);
        append_utf8(result, code);
    }

    static void append_utf8(std::string& result, std::uint32_t code) {
        const auto tail = [&](unsigned shift) { result += static_cast<char>(0x80U | ((code >> shift) & 0x3FU)); };
        if (code < 0x80) {
            result += static_cast<char>(code);
        } else if (code < 0x800) {
            result += static_cast<char>(0xC0U | (code >> 6U));
            tail(0);
        } else {
            result += static_cast<char>(0xE0U | (code >> 12U));
            tail(6);
            tail(0);
        }
    }

    double number() {
        double result = 0.0;
        const auto parsed = std::from_chars(rest_.data(), rest_.data() + rest_.size(), result);
        require(parsed.ec == std::errc(), "value expected");
        rest_.remove_prefix(static_cast<std::size_t>(parsed.ptr - rest_.data()));
        return result;
    }

    std::string_view rest_;
};

Json Json::parse(std::string_view text) {
    return JsonParser(text).document();
}

Json Json::read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot open " + path);
    }
    return parse(std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
}

double Json::number() const {
    if (const bool* truth = std::get_if<bool>(&value_)) {
        return *truth ? 1.0 : 0.0;
    }
    return std::get<double>(value_);
}

const Json* Json::find(std::string_view name) const {
    const Members& all = members();
    const auto found = all.find(name);
    return found == all.end() ? nullptr : &found->second;
}

const Json& Json::operator[](std::string_view name) const {
    const Json* found = find(name);
    if (found == nullptr) {
        throw std::runtime_error("JSON: no member " + std::string(name));
    }
    return *found;
}

void Json::merge(const Json& changes) {
    auto& own = std::get<Members>(value_);
    for (const auto& [name, change] : changes.members()) {
        const auto found = own.find(name);
        if (found != own.end() && found->second.is_object() && change.is_object()) {
            found->second.merge(change);
        } else {
            own.insert_or_assign(name, change);
        }
    }
}

std::string Json::to_text() const {
    std::string result;
    if (is_null()) {
        return "null";
    }
    if (is_text()) {
        return '"' + text() + '"';
    }
    if (const bool* truth = std::get_if<bool>(&value_)) {
        return *truth ? "true" : "false";
    }
    if (is_list()) {
        for (const Json& item : list()) {
            result += (result.empty() ? "" : ", ") + item.to_text();
        }
        return '[' + result + ']';
    }
    if (is_object()) {
        for (const auto& [name, member] : members()) {
            result += (result.empty() ? "" : ", ") + name + ": " + member.to_text();
        }
        return '{' + result + '}';
    }
    std::array<char, 32> digits{};
    const auto written = std::to_chars(digits.data(), digits.data() + digits.size(), number());
    return {digits.data(), written.ptr};
}

}  // namespace ot3::screen_test
