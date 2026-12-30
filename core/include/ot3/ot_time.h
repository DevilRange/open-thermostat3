#pragma once

#include <cstdint>
#include <optional>

namespace ot3::link {

// Deviation D1 (spec 02, 9.1) is in this file only. `wrap_safe` = false brings back the original, whose link stops when
// the counter wraps after 49.7 days: it compares the plain numbers and takes a deadline of 0 for "none".

/// True if `a_ms` lies after `b_ms`. With `wrap_safe` the difference decides, which is right for spans below 24.8 days.
[[nodiscard]] bool is_later(std::uint32_t a_ms, std::uint32_t b_ms, bool wrap_safe);

/// A moment that has to pass. It is cleared when it was acted on, so no comparison stays armed for days.
class Deadline {
public:
    explicit Deadline(bool wrap_safe) : wrap_safe_(wrap_safe) {}

    void set(std::uint32_t now_ms, std::uint32_t delay_ms);
    void clear() { at_ms_.reset(); }
    [[nodiscard]] bool is_set() const { return at_ms_.has_value(); }

    /// True after the moment, not at it (spec 02, 4.4).
    [[nodiscard]] bool has_passed(std::uint32_t now_ms) const;

private:
    std::optional<std::uint32_t> at_ms_;
    bool wrap_safe_;
};

/// Time stamps for the traffic log: the clock, moved on by one where needed so that no two entries are equal
/// (spec 02, 4.9, "Diagnostic output").
class LogClock {
public:
    explicit LogClock(bool wrap_safe) : wrap_safe_(wrap_safe) {}

    [[nodiscard]] std::uint32_t next(std::uint32_t now_ms);

private:
    std::optional<std::uint32_t> last_ms_;
    bool wrap_safe_;
};

}  // namespace ot3::link
