#pragma once

#include <esp_transport.h>

#include <atomic>
#include <cstdint>

namespace ot3::network {

/// A TCP connection for ESP-IDF's HTTP client that ends in time. The client itself starts its time limit anew with
/// every byte, so a server that sends one now and then would keep it for ever.
class BoundedLine {
public:
    struct Limits {
        /// From the start of the object on. Looking up the name and connecting have ESP-IDF's own limits instead, so
        /// with a name server that says nothing it takes half a minute in all.
        std::uint32_t longest_ms;
        std::uint32_t most_bytes;  ///< that are received
    };
    /// Ends when a limit is reached or `is_cancelled` is set.
    BoundedLine(const Limits& limits, const std::atomic<bool>& is_cancelled);
    BoundedLine(const BoundedLine&) = delete;
    BoundedLine(BoundedLine&&) = delete;
    BoundedLine& operator=(const BoundedLine&) = delete;
    BoundedLine& operator=(BoundedLine&&) = delete;
    ~BoundedLine();

    /// For the HTTP client; nothing if there was no memory.
    [[nodiscard]] esp_transport_handle_t handle() const { return tcp_ == nullptr ? nullptr : outer_; }

private:
    [[nodiscard]] bool is_over() const;
    [[nodiscard]] int wait(int longest_ms) const;
    [[nodiscard]] int read(char* target, int length, int longest_ms) const;
    [[nodiscard]] int connect(const char* host, int port, int longest_ms) const;

    [[nodiscard]] static const BoundedLine& line_of(esp_transport_handle_t handle);

    std::uint32_t begin_ms_;
    Limits limits_;
    mutable std::uint32_t received_bytes_ = 0;  // the client works with the handle, the owner of the object only looks
    const std::atomic<bool>& is_cancelled_;
    esp_transport_handle_t tcp_;    // ESP-IDF's own
    esp_transport_handle_t outer_;  // what the client sees
};

}  // namespace ot3::network
