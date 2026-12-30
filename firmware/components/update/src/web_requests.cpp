#include "ot3/update_device/web_requests.h"

#include <esp_attr.h>
#include <esp_http_server.h>

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string_view>

#include "http_request.h"
#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "ot3/update/back_order.h"

namespace ot3::update {

namespace {

constexpr const char* kJson = "application/json";
constexpr std::size_t kLongestOrder = 128;
constexpr std::uint32_t kLongestOrderMs = 3000;
constexpr std::uint32_t kLongestRestMs = 1000;  ///< the web server serves nobody else meanwhile
/// So long the first answer about the versions waits for the look into the other slot; the page gives up after 2.5 s.
constexpr std::uint32_t kLongestLookMs = 1500;
constexpr std::uint32_t kLookPauseMs = 50;

constexpr Refusal kBadOrder{"json", 400, "This request cannot be read. Nothing was changed."};

/// For every request of the task `OTA`; the lock sees to it that there is only one without an answer. In the PSRAM, no
/// interrupt uses it.
[[nodiscard]] HttpRequest& the_request() {
    EXT_RAM_BSS_ATTR static std::optional<HttpRequest> request;
    if (!request.has_value()) {
        request.emplace();
    }
    return *request;
}

/// The connection cannot stay open if a part of the body is still coming.
[[nodiscard]] bool refuse(httpd_req_t* raw, const Refusal& refusal, std::size_t left) {
    return send_refusal(raw, refusal) && forget_rest(raw, left, kLongestRestMs);
}

using Order = std::array<char, kLongestOrder>;

/// The whole body, or nothing if it is too long or does not come.
[[nodiscard]] std::optional<std::string_view> read_order(httpd_req_t* raw, Order& target) {
    const std::size_t length = raw->content_len;
    if (length > target.size()) {
        return std::nullopt;
    }
    const std::uint32_t begun_ms = board::now_ms();
    std::span<char> free = std::span(target).first(length);
    while (!free.empty()) {
        const int part = httpd_req_recv(raw, free.data(), free.size());
        if (part <= 0 || has_elapsed(board::now_ms(), begun_ms, kLongestOrderMs)) {
            return std::nullopt;
        }
        free = free.subspan(static_cast<std::size_t>(part));
    }
    return std::string_view(target.data(), length);
}

[[nodiscard]] bool has_extras_in_address(httpd_req_t* raw) {
    constexpr std::size_t kLongestQuery = 64;
    constexpr std::size_t kLongestValue = 4;
    std::array<char, kLongestQuery> query{};
    std::array<char, kLongestValue> value{};
    return httpd_req_get_url_query_str(raw, query.data(), query.size()) == ESP_OK &&
           httpd_query_key_value(query.data(), "removeExtras", value.data(), value.size()) == ESP_OK &&
           std::string_view(value.data()) == "1";
}

}  // namespace

bool WebRequests::upload(httpd_req_t* raw, const RequestHead& head) {
    if (const Refusal* const refusal = refusal_of(head, RequestKind::File); refusal != nullptr) {
        return refuse(raw, *refusal, raw->content_len);
    }
    if (!updater_.lock().try_take(LockHolder::File)) {
        return refuse(raw, kBusy, raw->content_len);
    }
    if (!updater_.make_ready() || !the_request().take_over(raw, raw->content_len, has_extras_in_address(raw))) {
        updater_.lock().release(LockHolder::File);
        return refuse(raw, kNoMemory, raw->content_len);
    }
    updater_.receive(the_request());
    return true;
}

bool WebRequests::go_back(httpd_req_t* raw, const RequestHead& head) {
    if (const Refusal* const refusal = refusal_of(head, RequestKind::Command); refusal != nullptr) {
        return refuse(raw, *refusal, raw->content_len);
    }
    Order order{};
    const std::optional<std::string_view> body = read_order(raw, order);
    if (!body.has_value()) {
        (void)send_refusal(raw, kBadOrder);
        return false;
    }
    const std::optional<bool> removes_extras = wants_extras_removed(*body);
    if (!removes_extras.has_value()) {
        return refuse(raw, kBadOrder, 0);
    }
    if (!updater_.lock().try_take(LockHolder::GoingBack)) {
        return refuse(raw, kBusy, 0);
    }
    if (!updater_.make_ready() || !the_request().take_over(raw, 0, *removes_extras)) {
        updater_.lock().release(LockHolder::GoingBack);
        return refuse(raw, kNoMemory, 0);
    }
    updater_.go_back(the_request());
    return true;
}

bool WebRequests::close(httpd_req_t* raw, const RequestHead& head) {
    if (const Refusal* const refusal = refusal_of(head, RequestKind::Command); refusal != nullptr) {
        return refuse(raw, *refusal, raw->content_len);
    }
    updater_.close_notice();
    return send_answer(raw, kOk, kJson, "{}") && forget_rest(raw, raw->content_len, kLongestRestMs);
}

bool WebRequests::progress(httpd_req_t* raw, const RequestHead& /*head*/) {
    const Progress::Text text = updater_.progress_text();
    return send_answer(raw, kOk, "text/plain", text.view());
}

bool WebRequests::state(httpd_req_t* raw, const RequestHead& /*head*/) {
    const std::uint32_t begun_ms = board::now_ms();
    while (!updater_.look_for_previous() && !has_elapsed(board::now_ms(), begun_ms, kLongestLookMs)) {
        board::wait_ms(kLookPauseMs);
    }
    std::array<char, kStateTextBytes> text{};
    return send_answer(raw, kOk, kJson, state_text(text, updater_.state(), has_password_));
}

}  // namespace ot3::update
