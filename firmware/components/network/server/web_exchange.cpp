#include "web_exchange.h"

#include <netinet/in.h>
#include <sys/socket.h>

#include <algorithm>
#include <charconv>

#include "compose.h"
#include "cut.h"
#include "ot3/board/time.h"
#include "ot3/elapsed.h"

namespace ot3::network {

namespace {

const char* status_line(std::uint16_t status) {
    switch (status) {
        case kOk:
            return "200 OK";
        case kFound:
            return "302 Found";
        case kBadRequest:
            return "400 Bad Request";
        case kUnauthorized:
            return "401 Unauthorized";
        case kForbidden:
            return "403 Forbidden";
        case kNotFound:
            return "404 Not Found";
        case kTimeout:
            return "408 Request Timeout";
        case kConflict:
            return "409 Conflict";
        case kLengthRequired:
            return "411 Length Required";
        case kUnsupportedMediaType:
            return "415 Unsupported Media Type";
        case kTooManyRequests:
            return "429 Too Many Requests";
        case kUnavailable:
            return "503 Service Unavailable";
        default:
            return "500 Internal Server Error";
    }
}

using WholeAddress = std::array<std::uint8_t, update::RequestHead::kAddressBytes>;

/// 192.0.2.7 is ::ffff:192.0.2.7. Zeros for anything else: lwIP is built without IPv6, as in the original.
WholeAddress address_in(const sockaddr_storage& storage) {
    const void* const generic = &storage;
    WholeAddress address{};
    if (storage.ss_family == AF_INET) {
        constexpr std::uint8_t kFilled = 0xFF;
        constexpr std::size_t kFilledBytes = 2;
        const void* const number = &static_cast<const sockaddr_in*>(generic)->sin_addr;
        const auto last = std::span(address).last(kIpv4Length);
        std::ranges::copy(std::span(static_cast<const std::uint8_t*>(number), kIpv4Length), last.begin());
        std::ranges::fill(std::span(address).last(kIpv4Length + kFilledBytes).first(kFilledBytes), kFilled);
    }
    return address;
}

}  // namespace

WebExchange::WebExchange(httpd_req_t* raw, WebMemory& memory) : raw_(raw), memory_(memory) {
    const std::string_view address = std::data(raw->uri);
    request_ = {
        .method = raw->method == HTTP_POST ? Method::Post : Method::Get,
        .path = front_of(address, address.find('?')),
        .accept = header("Accept", memory.accept),
        .authorization = header("Authorization", memory.authorization),
        .content_type = header("Content-Type", memory.content_type),
        .cookie = header("Cookie", memory.cookie),
        .body = {},
    };
}

std::string_view WebExchange::header(const char* name, HeaderText& target) {
    target.front() = '\0';
    // Also a text that had to be cut counts (B153); it has at least the part that was read.
    static_cast<void>(httpd_req_get_hdr_value_str(raw_, name, target.data(), target.size()));
    return target.data();
}

Ipv4 WebExchange::local_address() const {
    sockaddr_storage storage{};
    socklen_t size = sizeof(storage);
    void* const generic = &storage;
    Ipv4 address{};
    if (getsockname(httpd_req_to_sockfd(raw_), static_cast<sockaddr*>(generic), &size) == 0) {
        const WholeAddress whole = address_in(storage);
        std::ranges::copy(std::span(whole).last(kIpv4Length), address.begin());
    }
    return address;
}

update::RequestHead WebExchange::head() {
    sockaddr_storage storage{};
    socklen_t size = sizeof(storage);
    void* const generic = &storage;
    const bool is_known = getpeername(httpd_req_to_sockfd(raw_), static_cast<sockaddr*>(generic), &size) == 0;
    const bool tells_length = httpd_req_get_hdr_value_len(raw_, "Content-Length") > 0;
    return {
        .sender = is_known ? address_in(storage) : WholeAddress{},
        .host = header("Host", memory_.host),
        .origin = header("Origin", memory_.origin),
        .content_type = request_.content_type,
        .length = tells_length ? std::optional(body_length()) : std::nullopt,
        .is_in_setup = false,  // WebServer::serve() gives such a request to the portal, which has no updates
    };
}

WebExchange::Body WebExchange::receive(std::span<char> target) {
    constexpr std::uint32_t kLongestMs = 60'000;  // 64 KB take a second; a drop every 4 s must not hold up the others
    constexpr std::uint32_t kSilenceMs = 4900;    // a little less than recv_wait_timeout
    if (body_length() > target.size()) {
        return Body::TooLong;
    }
    const std::uint32_t begun_ms = board::now_ms();
    std::span<char> free = target.first(body_length());
    while (!free.empty()) {
        const std::uint32_t asked_ms = board::now_ms();
        const int length = httpd_req_recv(raw_, free.data(), free.size());
        if (length <= 0 && length != HTTPD_SOCK_ERR_TIMEOUT) {
            return Body::Lost;
        }
        free = free.subspan(static_cast<std::size_t>(std::max(length, 0)));
        // What came together with the headers is only handed over after the whole time of silence has gone.
        const std::uint32_t now_ms = board::now_ms();
        if (!free.empty() && (has_elapsed(now_ms, asked_ms, kSilenceMs) || elapsed_ms(now_ms, begun_ms) > kLongestMs)) {
            return Body::Silent;
        }
    }
    return Body::Complete;
}

WebExchange::Body WebExchange::receive_body() {
    const Body result = receive(memory_.body);
    if (result == Body::Complete) {
        request_.body = {memory_.body.data(), body_length()};
    }
    return result;
}

void WebExchange::set_header(const char* name, const char* value) {
    static_cast<void>(httpd_resp_set_hdr(raw_, name, value));  // fails only above 8 headers
}

void WebExchange::set_cookie(const Answer& answer) {
    constexpr std::string_view kEnd("\0", 1);
    if (answer.cookie == CookieChange::Set) {
        static_cast<void>(compose(cookie_, {
                                               "otsess=",
                                               {answer.session.data(), answer.session.size()},
                                               "; Path=/; HttpOnly; SameSite=Lax; Max-Age=2592000",
                                               kEnd,
                                           }));
        set_header("Set-Cookie", cookie_.data());
    } else if (answer.cookie == CookieChange::Clear) {
        set_header("Set-Cookie", "otsess=; Path=/; HttpOnly; SameSite=Lax; Max-Age=0");
    }
}

bool WebExchange::send(const Answer& answer) {
    if (answer.wait_ms > 0) {
        board::wait_ms(answer.wait_ms);
    }
    httpd_resp_set_status(raw_, status_line(answer.status));
    httpd_resp_set_type(raw_, answer.type == ContentType::Json ? "application/json" : "text/plain");
    set_header("Cache-Control", "no-store");
    set_cookie(answer);
    if (answer.to_login_page) {
        set_header("Location", "/login");
    }
    if (answer.to_setup_page) {
        set_header("Location", "http://192.168.4.1/");
    }
    if (answer.retry_after_s > 0) {
        *std::to_chars(retry_after_.begin(), std::prev(retry_after_.end()), answer.retry_after_s).ptr = '\0';
        set_header("Retry-After", retry_after_.data());
    }
    return httpd_resp_send(raw_, answer.text.data(), static_cast<ssize_t>(answer.text.size())) == ESP_OK;
}

bool WebExchange::send(const FoundFile& found) {
    if (found.file == nullptr) {
        return send(Answer{.status = kNotFound, .text = "Not found"});
    }
    const PageFile& file = *found.file;
    httpd_resp_set_type(raw_, file.content_type);
    set_header("Cache-Control", found.never_changes ? "max-age=604800, immutable" : "no-cache");
    if (file.zipped) {
        set_header("Content-Encoding", "gzip");
    }
    const void* const content = file.content.data();
    return httpd_resp_send(raw_, static_cast<const char*>(content), static_cast<ssize_t>(file.content.size())) ==
           ESP_OK;
}

void WebExchange::send_timeout() {
    set_header("Connection", "close");
    static_cast<void>(send(Answer{.status = kTimeout, .text = "The rest of the request did not come"}));
}

}  // namespace ot3::network
