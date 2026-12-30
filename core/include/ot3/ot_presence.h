#pragma once

#include <cstdint>
#include <string_view>

namespace ot3::link {

/// Whether the boiler has just answered. Only for `otStatus` of the web page and the OpenTherm icon of the screen; a
/// single answer that is missing changes it. Everything else goes by BoilerPresence::is_lost().
enum class Connection : std::uint8_t { None, Ok, Fault };

/// `otStatus` (spec 03c, 4.3).
[[nodiscard]] std::string_view text_of(Connection connection);

/// When the boiler answered last, and what follows from it (spec 02, 4.12).
class BoilerPresence {
public:
    static constexpr std::uint8_t kLostAfterS = 60;

    /// A restart counts like an answer: the boiler has a minute to show up, or `lost_after_s`.
    BoilerPresence(std::uint32_t now_ms, bool lost_until_answered, std::uint8_t lost_after_s = kLostAfterS)
        : last_answer_ms_(now_ms), lost_after_s_(lost_after_s), lost_until_answered_(lost_until_answered) {}

    /// An accepted answer. Ends "lost".
    void on_answer(std::uint32_t now_ms);

    /// In each pass: remembers a loss until the next answer.
    void update(std::uint32_t now_ms);

    /// No accepted answer for more than 60 s; the start counts as one. No heating or cooling may be requested then, and
    /// page, screen and MQTT say so.
    [[nodiscard]] bool is_lost(std::uint32_t now_ms) const;

    [[nodiscard]] Connection connection(std::uint32_t now_ms, bool boiler_fault) const;

    [[nodiscard]] bool has_answered() const { return has_answered_; }
    [[nodiscard]] std::uint32_t last_answer_ms() const { return last_answer_ms_; }

private:
    [[nodiscard]] std::uint32_t age_ms(std::uint32_t now_ms) const;

    std::uint32_t last_answer_ms_;
    std::uint8_t lost_after_s_;
    bool has_answered_ = false;
    bool is_known_lost_ = false;
    bool lost_until_answered_;
};

}  // namespace ot3::link
