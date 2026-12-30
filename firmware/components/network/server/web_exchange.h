#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>
#include <span>

#include "http.h"
#include "ot3/board/pinned.h"
#include "ot3/network/extra_route.h"
#include "page_files.h"
#include "radio.h"
#include "web_memory.h"

namespace ot3::network {

/// One request of a browser and its answer, in the task of the web server. The functions that send return true if the
/// connection can stay open.
class WebExchange : private board::Pinned {
public:
    WebExchange(httpd_req_t* raw, WebMemory& memory);

    /// Without its body until receive_body() has worked.
    [[nodiscard]] const Request& request() const { return request_; }
    [[nodiscard]] std::size_t body_length() const { return raw_->content_len; }

    /// The address of the unit at which the request has arrived; zeros if it is not known.
    [[nodiscard]] Ipv4 local_address() const;

    /// For the rules of an update. The texts are valid until the next request.
    [[nodiscard]] update::RequestHead head();
    /// Has somebody else answer. False: the connection has to be closed.
    [[nodiscard]] bool hand_over(const ExtraRoute& route) { return route.handler(raw_, head(), route.context); }

    enum class Body : std::uint8_t {
        Complete,
        Silent,   ///< nothing for 5 s, or all of it too slow
        Lost,     ///< the connection has gone
        TooLong,  ///< for this memory; nothing was read
    };
    [[nodiscard]] Body receive(std::span<char> target);
    /// Reads the body into the memory of the server; request() has it then.
    [[nodiscard]] Body receive_body();

    bool send(const Answer& answer);
    bool send(const FoundFile& found);
    /// The answer to a body that has not arrived. The connection has to be closed.
    void send_timeout();

private:
    [[nodiscard]] std::string_view header(const char* name, HeaderText& target);
    void set_cookie(const Answer& answer);
    void set_header(const char* name, const char* value);

    static constexpr std::size_t kLongestCookie = 128;
    static constexpr std::size_t kLongestNumber = 12;

    httpd_req_t* raw_;
    WebMemory& memory_;
    Request request_;
    std::array<char, kLongestCookie> cookie_{};  // the library keeps only the address of a header until it is sent
    std::array<char, kLongestNumber> retry_after_{};
};

}  // namespace ot3::network
