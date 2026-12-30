#pragma once

#include <esp_http_server.h>

#include <atomic>
#include <cstdint>
#include <span>
#include <string_view>

#include "browser_watch.h"
#include "live_feed.h"
#include "ot3/board/pinned.h"
#include "ot3/network/extra_route.h"
#include "ot3/network/unit.h"
#include "portal.h"
#include "web_crypto.h"
#include "web_requests.h"
#include "wifi_part.h"

namespace ot3::network {

class WebExchange;

/// The web server on port 80. It starts once and stays: neither a lost Wi-Fi nor a new address ends it, so its routes
/// and its memory exist once (B150).
class WebServer : private board::Pinned {
public:
    /// `version`: of the firmware, part of the addresses of the page's files. Lives for ever, as the others.
    WebServer(Unit& unit, WifiPart& wifi, std::string_view version, std::span<const ExtraRoute> extra_routes);

    /// In every pass of the main loop: starts the server if it does not run, and has the browsers told what is new.
    void pass();

private:
    using Handler = int (*)(httpd_req_t* raw);

    void open();
    [[nodiscard]] bool add_route(const char* path, int method, Handler handler);
    [[nodiscard]] bool add_socket_route();

    // In the task of the web server. False: the connection has to be closed.
    [[nodiscard]] bool serve(WebExchange& exchange);
    [[nodiscard]] bool serve_portal(WebExchange& exchange);
    [[nodiscard]] bool serve_file(WebExchange& exchange, std::uint32_t now_s);
    [[nodiscard]] bool serve_request(WebExchange& exchange, std::uint32_t now_s);
    [[nodiscard]] bool serve_extra(WebExchange& exchange, const ExtraRoute& route, std::uint32_t now_s);
    [[nodiscard]] bool serve_chip_upload(WebExchange& exchange, std::uint32_t now_s);
    [[nodiscard]] const ExtraRoute* find_extra(const Request& request) const;
    [[nodiscard]] bool take_message(httpd_req_t* raw);
    [[nodiscard]] bool admits_browser(httpd_req_t* raw);
    void send_state();

    Unit& unit_;
    std::string_view version_;
    std::span<const ExtraRoute> extra_routes_;
    WebDeviations fixes_;
    WebCrypto crypto_;
    const WifiPart& wifi_;
    WebRequests requests_;
    Portal portal_;
    LiveFeed feed_;
    void* handle_ = nullptr;  // of ESP-IDF; nothing: does not run
    std::uint32_t tried_ms_ = 0;
    bool was_tried_ = false;
    std::atomic<bool> is_sending_planned_ = false;
    std::uint32_t planned_ms_ = 0;
    BrowserWatch watch_;  // for the task of the server only
};

}  // namespace ot3::network
