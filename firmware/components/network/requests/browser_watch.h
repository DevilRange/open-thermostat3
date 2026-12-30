#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ot3::network {

/// Tells which browsers can take a state at once, so that the web server never waits for one. A browser
/// without room gets no state until it has room again; the newest one is as good as all it has missed.
class BrowserWatch {
public:
    static constexpr std::size_t kMostBrowsers = 7;
    static constexpr std::uint32_t kLongestFullMs = 5000;

    enum class Turn : std::uint8_t {
        Send,
        Skip,   ///< there is no room now
        Close,  ///< there has been no room for kLongestFullMs
    };
    /// Before every state, for every WebSocket. The state must be shorter than the room that poll() asks for, which is
    /// half of the send buffer of a connection.
    [[nodiscard]] Turn look_at(int socket, std::uint32_t now_ms);

private:
    struct Full {
        int socket = -1;
        std::uint32_t since_ms = 0;
    };
    [[nodiscard]] Full& place_for_new(std::uint32_t now_ms);

    std::array<Full, kMostBrowsers> full_{};
};

}  // namespace ot3::network
