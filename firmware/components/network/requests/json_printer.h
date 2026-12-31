#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace ot3::network {

/// Writes one JSON object or list into memory of the caller, laid out as the original does: a line for each member, two
/// blanks for each level (spec 03c, 4.1). An answer that does not fit is never handed out in part.
class JsonPrinter {
public:
    explicit JsonPrinter(std::span<char> target) : target_(target) {}

    void open_object();                       ///< the answer itself, or an item of a list
    void open_object(std::string_view name);  ///< a member
    void close_object() { close('}'); }
    void open_list();                       ///< the answer itself
    void open_list(std::string_view name);  ///< a member
    void close_list() { close(']'); }

    void number(std::string_view name, float value);  ///< `null` if it is not finite
    void whole(std::string_view name, std::int64_t value);
    void whole_if_known(std::string_view name, const std::optional<std::int64_t>& value);  ///< `null` if it is missing
    void flag(std::string_view name, bool value);
    void text(std::string_view name, std::string_view value);
    void text(std::string_view value);  ///< an item of a list

    /// The answer, or nothing if it was too long.
    [[nodiscard]] std::optional<std::string_view> result() const;

private:
    void begin_line();
    void begin_member(std::string_view name);
    void open(char bracket);
    void close(char bracket);
    void put(std::string_view piece);
    void put(char character) { put(std::string_view(&character, 1)); }
    void put_escaped(std::string_view text);

    std::span<char> target_;
    std::size_t length_ = 0;
    unsigned level_ = 0;
    bool is_empty_ = true;  ///< the innermost object or list has nothing in it yet
    bool too_long_ = false;
};

}  // namespace ot3::network
