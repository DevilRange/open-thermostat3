#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace ot3::network {

/// How long sending may take, however many pieces it goes out in.
class SendingTime {
public:
    using Clock = std::uint32_t (*)();  ///< milliseconds, may wrap

    SendingTime(Clock clock, std::uint32_t limit_ms) : clock_(clock), begin_ms_(clock()), limit_ms_(limit_ms) {}

    /// 0: it is over.
    [[nodiscard]] std::uint32_t left_ms() const;

private:
    Clock clock_;
    std::uint32_t begin_ms_;
    std::uint32_t limit_ms_;
};

/// Sends everything into a connection. False: it did not all go out, and the connection is of no use any more.
[[nodiscard]] bool send_in_time(int socket, std::span<const char> data, int flags, const SendingTime& time);

}  // namespace ot3::network
