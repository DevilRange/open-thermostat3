#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <span>
#include <string_view>

#include "live_schedule.h"
#include "ot3/board/lock.h"
#include "ot3/network/readings.h"
#include "ot3/network/unit.h"
#include "sign_in.h"
#include "web_deviations.h"

namespace ot3::network {

/// Brings the state for the browsers and the rule for the login from the main loop to the task of the web server. Only
/// the newest state counts: one that nobody has fetched yet is replaced.
class LiveFeed {
public:
    static constexpr std::size_t kLongestState = 1024;

    struct Memory {
        Readings readings;  ///< too large for the stack of the main loop
        std::array<char, kLongestState> draft{};
        std::array<char, kLongestState> state{};  ///< behind the lock
    };

    LiveFeed(Memory& memory, const WebDeviations& fixes) : memory_(memory), fixes_(fixes) {}

    /// From any task: a browser has come, or something has changed that is no setting.
    void ask() { schedule_.ask(); }

    /// In every pass of the main loop.
    void update(MainLoop& main);
    [[nodiscard]] bool has_news() const { return has_news_.load(); }

    // In the task of the web server.
    [[nodiscard]] LoginRule login_rule() const;
    /// The newest state, copied into `target`.
    [[nodiscard]] std::string_view fetch(std::span<char, kLongestState> target);

private:
    Memory& memory_;
    WebDeviations fixes_;
    LiveSchedule schedule_;
    std::atomic<bool> has_news_ = false;

    mutable board::Lock lock_;  // for what follows
    LoginRule rule_;
    std::size_t state_length_ = 0;
};

}  // namespace ot3::network
