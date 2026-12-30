#pragma once

#include <esp_http_server.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace ot3::update_test {

/// ESP-IDF's web server with one request, whose browser the test plays. As there, nothing more is read once the whole
/// body has been read, and a request that was taken over is the only one that can read the rest.
struct WebDouble {
    // What the browser does
    std::string body;                 ///< what it still sends
    std::size_t most_at_once = 700;   ///< bytes per call
    std::uint32_t silence_ms = 1000;  ///< time until the server gives up waiting when nothing comes
    std::uint32_t pause_ms = 1;       ///< before each piece
    /// Time goes on; without it only `now_ms` does.
    std::function<void(std::uint32_t)> wait;
    bool closes_after_body = false;
    bool has_memory = true;

    // What it gets
    std::string status = "200 OK";
    std::string type;
    std::string text;
    int answers = 0;
    /// Called with every answer, also with one that comes after the handler has returned.
    std::function<void(const std::string&)> hears;
    int completed = 0;  ///< requests that were taken over and given back
    /// Called each time that one is given back.
    std::function<void()> gets_back;
    std::uint32_t now_ms = 0;

    httpd_req_t request{};
    std::size_t left = 0;     ///< of the body, for the request that may read it
    int cut_connections = 0;  ///< closed by the program, because something is still coming
    std::unique_ptr<httpd_req_t> copy;

    /// A request that was taken over, on another connection. Its browser goes on sending as this one does.
    struct Earlier {
        std::unique_ptr<httpd_req_t> copy;
        std::string body;
        std::size_t left = 0;
    };
    std::optional<Earlier> earlier;
};

[[nodiscard]] WebDouble& web();

/// A new connection with this request. The body has `length` bytes according to the browser.
void begin_request(const std::string& address, std::string body, std::size_t length);
/// The same while the request before it, which was taken over, has not been given back.
void begin_second_request(const std::string& address, std::string body, std::size_t length);

}  // namespace ot3::update_test
