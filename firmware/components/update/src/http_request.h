#pragma once

#include <esp_http_server.h>

#include <array>
#include <cstdint>

#include "ot3/update/state_text.h"
#include "ot3/update_device/upload.h"

namespace ot3::update {

inline constexpr int kOk = 200;

/// Sends JSON or text with this HTTP status. False if the connection is gone.
bool send_answer(httpd_req_t* raw, int http_status, const char* type, std::string_view text);
bool send_refusal(httpd_req_t* raw, const Refusal& refusal);

/// A request that has left the task of the web server, so that it goes on serving others, and is answered by the task
/// `OTA`. One object is used again and again; the update lock sees to it that it has one request at a time, beside one
/// that has its answer already and whose rest is still being read.
class HttpRequest final : public Upload {
public:
    HttpRequest() = default;
    ~HttpRequest() = default;
    HttpRequest(const HttpRequest&) = delete;
    HttpRequest& operator=(const HttpRequest&) = delete;
    HttpRequest(HttpRequest&&) = delete;
    HttpRequest& operator=(HttpRequest&&) = delete;

    /// In the task of the web server, whose handler returns after that. body_bytes: what has not been read of the body.
    /// False: no memory, and `raw` stays there.
    [[nodiscard]] bool take_over(httpd_req_t* raw, std::size_t body_bytes, bool removes_extras);

    [[nodiscard]] std::size_t file_bytes() const override { return length_; }
    [[nodiscard]] bool removes_extras() const override { return removes_extras_; }
    [[nodiscard]] Arrival receive(std::span<std::uint8_t> room) override;
    void accept(std::string_view version) override;
    void refuse(const Refusal& refusal) override;
    void finish() override;

private:
    /// A request that has its answer.
    struct Answered {
        httpd_req_t* raw = nullptr;
        std::size_t left = 0;  ///< of its body
    };

    [[nodiscard]] Answered leave();

    // Of the one who has the update lock
    httpd_req_t* raw_ = nullptr;
    std::size_t length_ = 0;
    std::size_t received_ = 0;
    bool removes_extras_ = false;
    std::array<char, kStateTextBytes> text_{};

    Answered answered_;  ///< only for the task `OTA`
};

/// Reads what is still coming of a body and forgets it, so that the browser gets the answer and the rest is not taken
/// for the next request. False if that lasts longer than `longest_ms`: then the connection has to be closed.
[[nodiscard]] bool forget_rest(httpd_req_t* raw, std::size_t left, std::uint32_t longest_ms);

}  // namespace ot3::update
