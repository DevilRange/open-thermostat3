#include "timed_send.h"

#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>

#include <algorithm>

namespace ot3::network {

namespace {

void set_longest_wait(int socket, std::uint32_t wait_ms) {
    constexpr std::uint32_t kPerSecond = 1000;
    timeval wait{};
    wait.tv_sec = static_cast<time_t>(wait_ms / kPerSecond);
    wait.tv_usec = static_cast<suseconds_t>(wait_ms % kPerSecond) * suseconds_t{kPerSecond};
    static_cast<void>(::setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait)));
}

}  // namespace

std::uint32_t SendingTime::left_ms() const {
    const std::uint32_t passed_ms = clock_() - begin_ms_;
    return passed_ms < limit_ms_ ? limit_ms_ - passed_ms : 0;
}

bool send_in_time(int socket, std::span<const char> data, int flags, const SendingTime& time) {
    constexpr std::uint32_t kShortestMs = 1;  // 0 would mean for ever
    while (!data.empty()) {
        const std::uint32_t left_ms = time.left_ms();
        set_longest_wait(socket, std::max(left_ms, kShortestMs));
        const ssize_t sent = ::send(socket, data.data(), data.size(), flags);
        if (sent <= 0 || (left_ms == 0 && static_cast<std::size_t>(sent) < data.size())) {
            return false;
        }
        data = data.subspan(static_cast<std::size_t>(sent));
    }
    return true;
}

}  // namespace ot3::network
