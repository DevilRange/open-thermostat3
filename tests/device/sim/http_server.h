#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ot3::sim {

/// A server somewhere in the network of the unit. The simulated ESP-IDF functions (idf_http.cpp) reach only this one,
/// whatever the address. Every answer is made up by the test.
class HttpServer {
public:
    struct Piece {
        std::uint32_t after_ms = 0;  ///< since the piece before it, or since the connection
        std::string bytes;
    };
    struct Answer {
        std::uint32_t connects_after_ms = 0;
        bool is_there = true;  ///< false: the connection is refused
        std::vector<Piece> pieces;
        std::string repeated;  ///< comes again and again after the pieces, `repeats_every_ms` apart
        std::uint32_t repeats_every_ms = 1;
        bool closes = true;  ///< after the last piece; otherwise it falls silent
    };

    HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;
    HttpServer(HttpServer&&) = delete;
    HttpServer& operator=(HttpServer&&) = delete;
    ~HttpServer();
    [[nodiscard]] static HttpServer& current();

    /// A complete answer at once.
    [[nodiscard]] static Answer with(int status, std::string_view body);

    Answer answer;                      ///< to every request from now on
    std::vector<std::string> requests;  ///< complete, with the head
    std::vector<std::string> hosts;     ///< who was to be reached, one entry for each connection
    int open_connections = 0;
};

}  // namespace ot3::sim
