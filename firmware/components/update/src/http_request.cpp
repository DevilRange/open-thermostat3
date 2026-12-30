#include "http_request.h"

#include <lwip/sockets.h>

#include <algorithm>
#include <charconv>
#include <utility>

#include "ot3/board/time.h"
#include "ot3/elapsed.h"

namespace ot3::update {

namespace {

constexpr const char* kJson = "application/json";
constexpr std::uint32_t kLongestRestMs = 10'000;  ///< a whole file takes a few seconds
constexpr long kSilenceS = 5;                     ///< as the web server has it for its own requests

void set_longest_wait(httpd_req_t* raw, long seconds) {
    const timeval limit{.tv_sec = seconds, .tv_usec = 0};
    (void)lwip_setsockopt(httpd_req_to_sockfd(raw), SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
}

}  // namespace

bool send_answer(httpd_req_t* raw, int http_status, const char* type, std::string_view text) {
    constexpr std::size_t kStatusBytes = 16;
    std::array<char, kStatusBytes> status{};  // "404 Refused"; browsers look only at the number
    char* const end = std::to_chars(status.begin(), status.end(), http_status).ptr;
    std::ranges::copy(http_status == kOk ? std::string_view(" OK") : std::string_view(" Refused"), end);
    (void)httpd_resp_set_status(raw, status.data());
    (void)httpd_resp_set_type(raw, type);
    (void)httpd_resp_set_hdr(raw, "Cache-Control", "no-store");
    return httpd_resp_send(raw, text.data(), static_cast<ssize_t>(text.size())) == ESP_OK;
}

bool send_refusal(httpd_req_t* raw, const Refusal& refusal) {
    std::array<char, kStateTextBytes> text{};
    return send_answer(raw, refusal.http_status, kJson, refusal_text(text, refusal.code, refusal.text));
}

bool forget_rest(httpd_req_t* raw, std::size_t left, std::uint32_t longest_ms) {
    constexpr std::size_t kPieceBytes = 1024;
    std::array<char, kPieceBytes> forgotten{};
    const std::uint32_t begun_ms = board::now_ms();
    while (left > 0 && !has_elapsed(board::now_ms(), begun_ms, longest_ms)) {
        const int length = httpd_req_recv(raw, forgotten.data(), std::min(left, forgotten.size()));
        if (length > 0) {
            left -= static_cast<std::size_t>(length);
        } else if (length != HTTPD_SOCK_ERR_TIMEOUT) {
            return false;
        }
    }
    return left == 0;
}

bool HttpRequest::take_over(httpd_req_t* raw, std::size_t body_bytes, bool removes_extras) {
    length_ = body_bytes;
    received_ = 0;
    removes_extras_ = removes_extras;
    return httpd_req_async_handler_begin(raw, &raw_) == ESP_OK;
}

Arrival HttpRequest::receive(std::span<std::uint8_t> room) {
    if (received_ == 0) {
        set_longest_wait(raw_, 1);
    }
    void* const target = room.data();
    const int length = httpd_req_recv(raw_, static_cast<char*>(target), room.size());
    if (length > 0) {
        received_ += static_cast<std::size_t>(length);
        return {.kind = Arrival::Kind::Bytes, .bytes = static_cast<std::size_t>(length)};
    }
    return {.kind = length == HTTPD_SOCK_ERR_TIMEOUT ? Arrival::Kind::Silence : Arrival::Kind::Closed};
}

void HttpRequest::accept(std::string_view version) {
    (void)send_answer(raw_, kOk, kJson, accepted_text(text_, version));
    answered_ = leave();
    finish();
}

/// The connection stays with the task until finish(), so that the browser's next request on it finds the lock free.
void HttpRequest::refuse(const Refusal& refusal) {
    (void)send_answer(raw_, refusal.http_status, kJson, refusal_text(text_, refusal.code, refusal.text));
    answered_ = leave();
}

HttpRequest::Answered HttpRequest::leave() {
    return {.raw = std::exchange(raw_, nullptr), .left = length_ - received_};
}

/// The web server does not know that a part of the body may still come, and would take it for the next request.
void HttpRequest::finish() {
    const Answered old = std::exchange(answered_, {});
    if (old.raw == nullptr) {
        return;
    }
    set_longest_wait(old.raw, 1);
    if (!forget_rest(old.raw, old.left, kLongestRestMs)) {
        (void)lwip_shutdown(httpd_req_to_sockfd(old.raw), SHUT_RDWR);  // the server sees the end and closes it
    }
    set_longest_wait(old.raw, kSilenceS);
    (void)httpd_req_async_handler_complete(old.raw);
}

}  // namespace ot3::update
