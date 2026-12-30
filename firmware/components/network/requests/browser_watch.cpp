#include "browser_watch.h"

#include <sys/poll.h>

#include <algorithm>

#include "ot3/elapsed.h"

namespace ot3::network {

namespace {

bool has_room(int socket) {
    pollfd question{.fd = socket, .events = POLLOUT, .revents = 0};
    // An error counts as room: sending fails then, and the connection is closed.
    return ::poll(&question, 1, 0) != 0;
}

}  // namespace

BrowserWatch::Turn BrowserWatch::look_at(int socket, std::uint32_t now_ms) {
    Full* const known = std::ranges::find(full_, socket, &Full::socket);
    const bool is_known = known != full_.end();
    if (has_room(socket)) {
        if (is_known) {
            *known = {};
        }
        return Turn::Send;
    }
    Full& entry = is_known ? *known : place_for_new(now_ms);
    if (!is_known) {
        entry = {.socket = socket, .since_ms = now_ms};
    }
    if (elapsed_ms(now_ms, entry.since_ms) < kLongestFullMs) {
        return Turn::Skip;
    }
    entry = {};
    return Turn::Close;
}

/// If no place is free, the oldest is of a connection that has ended meanwhile.
BrowserWatch::Full& BrowserWatch::place_for_new(std::uint32_t now_ms) {
    if (Full* const free = std::ranges::find(full_, -1, &Full::socket); free != full_.end()) {
        return *free;
    }
    return *std::ranges::max_element(full_, {},
                                     [now_ms](const Full& entry) { return elapsed_ms(now_ms, entry.since_ms); });
}

}  // namespace ot3::network
