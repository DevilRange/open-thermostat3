#pragma once
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ot3::screen_test {

// Small JSON reader for test data. Throws an exception on anything that is not valid, not there or of another type.
class Json {
public:
    using List = std::vector<Json>;
    using Members = std::map<std::string, Json, std::less<>>;

    Json() = default;
    explicit Json(std::string text) : value_(std::move(text)) {}
    explicit Json(List list) : value_(std::move(list)) {}
    explicit Json(double number) : value_(number) {}

    [[nodiscard]] static Json parse(std::string_view text);
    [[nodiscard]] static Json read_file(const std::string& path);

    [[nodiscard]] bool is_null() const { return std::holds_alternative<std::monostate>(value_); }
    [[nodiscard]] bool is_text() const { return std::holds_alternative<std::string>(value_); }
    [[nodiscard]] bool is_list() const { return std::holds_alternative<List>(value_); }
    [[nodiscard]] bool is_object() const { return std::holds_alternative<Members>(value_); }

    [[nodiscard]] double number() const;  // also of true (1) and false (0)
    [[nodiscard]] int whole() const { return static_cast<int>(number()); }
    [[nodiscard]] bool truth() const { return number() != 0.0; }
    [[nodiscard]] const std::string& text() const { return std::get<std::string>(value_); }
    [[nodiscard]] const List& list() const { return std::get<List>(value_); }
    [[nodiscard]] const Members& members() const { return std::get<Members>(value_); }

    [[nodiscard]] const Json* find(std::string_view name) const;  // nullptr if there is no such member
    [[nodiscard]] const Json& operator[](std::string_view name) const;

    // Takes over all members of `changes`, objects member by member.
    void merge(const Json& changes);
    void set(const std::string& name, Json value) {
        std::get<Members>(value_).insert_or_assign(name, std::move(value));
    }
    [[nodiscard]] std::string to_text() const;

private:
    friend class JsonParser;
    std::variant<std::monostate, double, bool, std::string, List, Members> value_;
};

}  // namespace ot3::screen_test
