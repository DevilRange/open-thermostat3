#pragma once

#include <cstdint>
#include <optional>

namespace ot3::bluetooth {

/// Notices a radio that is stuck. NimBLE waits without a limit for the radio to report the end of a connection, of an
/// attempt to connect or of a scan, and until then it refuses whatever that stands in the way of. One report that
/// never comes, and no thermometer would be read or heard until the unit is restarted. An addition of ours, not a
/// rule of the original. Only refusals count: a thermometer that is silent, out of reach
/// or without a battery refuses nothing.
class RadioWatch {
public:
    enum class Work : std::uint8_t { Scan, Connection };
    enum class News : std::uint8_t { None, ResetNow, WorksAgain };

    struct Notice {
        News news = News::None;
        std::uint32_t resets = 0;  ///< with this one, since the radio last brought something to its end
    };

    /// How it stands in this pass. `wants_...`: somebody still tries it.
    struct State {
        bool is_ready;
        bool is_scanning;
        bool is_connecting;
        bool wants_scan;
        bool wants_connection;
    };

    /// NimBLE has been told to begin this and has done so, or has refused it at once.
    void asked(std::uint32_t now_ms, Work work, bool has_begun);
    /// In every pass, after everything that could ask. Between two resets that do not help the time doubles, up to an
    /// hour; it never gives up.
    [[nodiscard]] Notice pass(std::uint32_t now_ms, const State& state);

    /// Longer than the 40 s that a connection can take to close, in which the next one is refused as well.
    static constexpr std::uint32_t kFirstWaitMs = 68'000;
    static constexpr std::uint32_t kLongestWaitMs = 3'600'000;

private:
    /// One for each kind of work, because a scan can go well while every connection is refused.
    struct Clock {
        std::optional<std::uint32_t> refused_since_ms;
        bool has_begun = false;  // and its end has not been seen
        bool has_ended = false;  // since the last pass
    };
    [[nodiscard]] static bool has_ended(Clock& clock, bool is_running);
    [[nodiscard]] bool is_over(std::uint32_t now_ms, const Clock& clock) const;

    Clock scan_;
    Clock connection_;
    std::uint32_t wait_ms_ = kFirstWaitMs;
    std::uint32_t resets_ = 0;
};

}  // namespace ot3::bluetooth
