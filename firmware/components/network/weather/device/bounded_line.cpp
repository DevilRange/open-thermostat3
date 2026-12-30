#include "bounded_line.h"

#include <esp_transport_tcp.h>

#include <algorithm>

#include "ot3/board/time.h"
#include "ot3/elapsed.h"

namespace ot3::network {

BoundedLine::BoundedLine(const Limits& limits, const std::atomic<bool>& is_cancelled)
    : begin_ms_(board::now_ms()),
      limits_(limits),
      is_cancelled_(is_cancelled),
      tcp_(esp_transport_tcp_init()),
      outer_(esp_transport_init()) {
    if (handle() == nullptr) {
        return;
    }
    using Handle = esp_transport_handle_t;
    static_cast<void>(esp_transport_set_context_data(outer_, this));
    static_cast<void>(esp_transport_set_func(
        outer_,
        [](Handle self, const char* host, int port, int longest_ms) {
            return line_of(self).connect(host, port, longest_ms);
        },
        [](Handle self, char* target, int length, int longest_ms) {
            return line_of(self).read(target, length, longest_ms);
        },
        [](Handle self, const char* bytes, int length, int longest_ms) {
            return esp_transport_write(line_of(self).tcp_, bytes, length, longest_ms);
        },
        [](Handle self) { return esp_transport_close(line_of(self).tcp_); },
        [](Handle self, int longest_ms) { return line_of(self).wait(longest_ms); },
        [](Handle self, int longest_ms) { return esp_transport_poll_write(line_of(self).tcp_, longest_ms); },
        [](Handle /*self*/) { return 0; }));
}

BoundedLine::~BoundedLine() {
    static_cast<void>(esp_transport_destroy(outer_));
    static_cast<void>(esp_transport_destroy(tcp_));
}

const BoundedLine& BoundedLine::line_of(esp_transport_handle_t handle) {
    return *static_cast<const BoundedLine*>(esp_transport_get_context_data(handle));
}

bool BoundedLine::is_over() const {
    return is_cancelled_.load() || has_elapsed(board::now_ms(), begin_ms_, limits_.longest_ms);
}

int BoundedLine::connect(const char* host, int port, int longest_ms) const {
    constexpr int kFailed = -1;
    if (is_over()) {
        return kFailed;
    }
    const int socket = esp_transport_connect(tcp_, host, port, longest_ms);
    // Without this a request that was cancelled meanwhile would still be sent, with key and place.
    return is_over() ? kFailed : socket;
}

/// As esp_transport_poll_read(): 0 if nothing came in this time.
int BoundedLine::wait(int longest_ms) const {
    constexpr int kLookMs = 200;
    for (int left_ms = longest_ms; left_ms > 0; left_ms -= kLookMs) {
        const int ready = is_over() ? 0 : esp_transport_poll_read(tcp_, std::min(left_ms, kLookMs));
        if (is_over()) {  // also if something came in the same moment
            return ERR_TCP_TRANSPORT_CONNECTION_FAILED;
        }
        if (ready != 0) {
            return ready;
        }
    }
    return 0;
}

int BoundedLine::read(char* target, int length, int longest_ms) const {
    const int ready = wait(longest_ms);
    if (ready < 0 || received_bytes_ >= limits_.most_bytes) {
        return ERR_TCP_TRANSPORT_CONNECTION_FAILED;
    }
    if (ready == 0) {
        return ERR_TCP_TRANSPORT_CONNECTION_TIMEOUT;
    }
    const int count = esp_transport_read(tcp_, target, length, longest_ms);
    received_bytes_ += static_cast<std::uint32_t>(std::max(count, 0));
    return count;
}

}  // namespace ot3::network
