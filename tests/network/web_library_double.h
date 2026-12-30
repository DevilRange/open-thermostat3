#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

/// ESP-IDF's web server with one connection, whose browser the test plays. It has no tasks: a job runs at once.
namespace ot3::test {

struct WebLibrary {
    // What the browser sends
    std::string sent;
    std::size_t most_at_once = 1000;
    bool breaks_off = false;
    std::map<std::string, std::string> headers;
    int socket = -1;

    // What comes back
    std::string status = "200 OK";
    std::string text;
    std::string location;
    std::string cookie;  ///< the last that was set

    std::size_t reads = 0;  ///< how often a piece of the body was asked for
    std::uint32_t now_ms = 0;

    // The server
    bool can_start = true;
    int starts = 0;
    void* context = nullptr;
    std::vector<httpd_uri_t> routes;
};

/// The one that the functions of the library work with. A test begins with a new one: `web_library() = {}`.
[[nodiscard]] WebLibrary& web_library();

}  // namespace ot3::test
