#include "web_server.h"

#include <esp_log.h>
#include <sdkconfig.h>
#include <sys/socket.h>

#include <algorithm>
#include <array>
#include <optional>
#include <span>

#include "ot3/board/stm_updater.h"
#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "page_table.h"
#include "timed_send.h"
#include "web_exchange.h"
#include "web_memory.h"

namespace ot3::network {

namespace {

constexpr const char* kTag = "web";
// As the original; the oldest is closed for a new one.
constexpr std::size_t kMostConnections = BrowserWatch::kMostBrowsers;
constexpr std::size_t kOwnSockets = 3;    // of the library, beside those of the browsers
constexpr std::size_t kOtherSockets = 5;  // MQTT, set-up portal, weather, two in reserve
static_assert(kOwnSockets + kMostConnections + kOtherSockets <= CONFIG_LWIP_MAX_SOCKETS,
              "with all places taken, the network library drops a new browser before an old one can make room");
static_assert(kLongestChipProgram == board::StmUpdater::kMostBytes);
constexpr std::uint32_t kLostPlanMs = 30'000;  // a job can get lost when memory is short
constexpr std::uint16_t kSilenceS = 5;
constexpr std::uint32_t kSilenceMs = 5000;

WebServer& server_of(const httpd_req_t* raw) {
    return *static_cast<WebServer*>(httpd_get_global_user_ctx(raw->handle));
}

/// Sends everything or fails; the library's own function may stop half-way, and the browser would take the next message
/// for the rest.
int send_all(httpd_handle_t /*server*/, int socket, const char* data, std::size_t length, int flags) {
    const SendingTime time(board::now_ms, kSilenceMs + static_cast<std::uint32_t>(length));  // 1000 bytes/s are enough
    return send_in_time(socket, {data, length}, flags, time) ? static_cast<int>(length) : HTTPD_SOCK_ERR_FAIL;
}

esp_err_t prepare_connection(httpd_handle_t server, int socket) {
    return httpd_sess_set_send_override(server, socket, send_all);
}

httpd_config_t configuration(void* server) {
    constexpr std::size_t kStack = 6144;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = kStack;
    config.max_open_sockets = kMostConnections;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = kSilenceS;
    config.send_wait_timeout = kSilenceS;
    config.global_user_ctx = server;
    config.global_user_ctx_free_fn = [](void* /*server*/) {};  // it lives for ever
    config.open_fn = prepare_connection;
    config.uri_match_fn = httpd_uri_match_wildcard;
    return config;
}

esp_err_t result_of(bool stays_open) {
    return stays_open ? ESP_OK : ESP_FAIL;
}

}  // namespace

WebServer::WebServer(Unit& unit, WifiPart& wifi, std::string_view version, std::span<const ExtraRoute> extra_routes)
    : unit_(unit),
      version_(version),
      extra_routes_(extra_routes),
      wifi_(wifi),
      requests_(unit, crypto_, reserved::web_memory().answer, reserved::web_memory().readings, fixes_, &wifi),
      portal_(unit, wifi, reserved::web_memory().answer),
      feed_(reserved::web_memory().feed, fixes_) {}

void WebServer::pass() {
    constexpr std::uint32_t kRetryMs = 30'000;
    // A job of the main loop itself runs at once.
    static_cast<void>(unit_.in_main_loop([this](MainLoop& main) { feed_.update(main); }));
    if (handle_ == nullptr) {
        if (!was_tried_ || has_elapsed(board::now_ms(), tried_ms_, kRetryMs)) {
            open();
        }
        return;
    }
    const std::uint32_t now_ms = board::now_ms();
    if (!feed_.has_news() || (is_sending_planned_ && !has_elapsed(now_ms, planned_ms_, kLostPlanMs))) {
        return;
    }
    is_sending_planned_ = true;
    planned_ms_ = now_ms;
    const esp_err_t result =
        httpd_queue_work(handle_, [](void* server) { static_cast<WebServer*>(server)->send_state(); }, this);
    if (result != ESP_OK) {
        is_sending_planned_ = false;  // the next pass tries again
    }
}

void WebServer::open() {
    was_tried_ = true;
    tried_ms_ = board::now_ms();
    const httpd_config_t config = configuration(this);
    httpd_handle_t handle = nullptr;
    const esp_err_t result = httpd_start(&handle, &config);
    if (result != ESP_OK) {  // no reason to stop the heating
        ESP_LOGE(kTag, "web server: %s", esp_err_to_name(result));
        return;
    }
    const auto answer = [](httpd_req_t* raw) {
        WebExchange exchange(raw, reserved::web_memory());
        return result_of(server_of(raw).serve(exchange));
    };
    handle_ = handle;
    // The first one that fits counts.
    if (!add_socket_route() || !add_route("/*", HTTP_GET, answer) || !add_route("/*", HTTP_POST, answer)) {
        ESP_LOGE(kTag, "a route is missing");
    }
}

bool WebServer::add_route(const char* path, int method, Handler handler) {
    httpd_uri_t route{};
    route.uri = path;
    route.method = static_cast<httpd_method_t>(method);
    route.handler = handler;
    return httpd_register_uri_handler(handle_, &route) == ESP_OK;
}

bool WebServer::add_socket_route() {
    httpd_uri_t route{};
    route.uri = "/ws";
    route.method = HTTP_GET;
    route.handler = [](httpd_req_t* raw) { return result_of(server_of(raw).take_message(raw)); };
    route.is_websocket = true;
    route.ws_pre_handshake_cb = [](httpd_req_t* raw) { return result_of(server_of(raw).admits_browser(raw)); };
    route.ws_post_handshake_cb = [](httpd_req_t* raw) {
        server_of(raw).feed_.ask();
        return ESP_OK;
    };
    return httpd_register_uri_handler(handle_, &route) == ESP_OK;
}

bool WebServer::serve_portal(WebExchange& exchange) {
    constexpr std::uint32_t kPauseMs = 100;
    const Request& request = exchange.request();
    if (Portal::is_file(request)) {
        return exchange.send(
            find_file(page_files(), {.path = request.path, .version = version_, .in_setup_mode = true}));
    }
    if (const std::optional<Answer> refusal = portal_.refuse_early(request, exchange.body_length())) {
        return exchange.send(*refusal);
    }
    if (Portal::reads_body(request) && exchange.receive_body() != WebExchange::Body::Complete) {
        return false;
    }
    std::optional<Answer> answer = portal_.answer(request);
    while (!answer.has_value()) {  // a search
        board::wait_ms(kPauseMs);
        answer = portal_.answer(request);
    }
    return exchange.send(*answer);
}

bool WebServer::serve(WebExchange& exchange) {
    if (wifi_.is_from_setup(exchange.local_address())) {
        return serve_portal(exchange);
    }
    const std::uint32_t now_s = board::uptime_s();
    requests_.take(feed_.login_rule());
    if (const ExtraRoute* const route = find_extra(exchange.request())) {
        return serve_extra(exchange, *route, now_s);
    }
    if (exchange.request().method == Method::Post && exchange.request().path == "/fw-upload-stm") {
        return serve_chip_upload(exchange, now_s);
    }
    if (exchange.request().method == Method::Get && !WebRequests::knows(exchange.request())) {
        return serve_file(exchange, now_s);
    }
    return serve_request(exchange, now_s);
}

const ExtraRoute* WebServer::find_extra(const Request& request) const {
    const auto route = std::ranges::find_if(extra_routes_, [&request](const ExtraRoute& known) {
        return known.is_post == (request.method == Method::Post) && known.path == request.path;
    });
    return route == extra_routes_.end() ? nullptr : &*route;
}

bool WebServer::serve_extra(WebExchange& exchange, const ExtraRoute& route, std::uint32_t now_s) {
    if (const std::optional<Answer> refusal = requests_.refuse_unsigned(exchange.request(), now_s)) {
        return exchange.send(*refusal);
    }
    return exchange.hand_over(route);
}

bool WebServer::serve_chip_upload(WebExchange& exchange, std::uint32_t now_s) {
    if (const std::optional<Answer> refusal = requests_.refuse_unsigned(exchange.request(), now_s)) {
        return exchange.send(*refusal);
    }
    ChipUpload upload(unit_);
    if (const std::optional<Answer> refusal = upload.begin(exchange.head())) {
        return exchange.send(*refusal);
    }
    const std::span<char> memory = reserved::web_memory().chip_program;
    const WebExchange::Body body = exchange.receive(memory);
    if (body == WebExchange::Body::Silent) {
        exchange.send_timeout();
    }
    return body == WebExchange::Body::Complete && exchange.send(upload.install(memory.first(exchange.body_length())));
}

bool WebServer::serve_file(WebExchange& exchange, std::uint32_t now_s) {
    if (const std::optional<Answer> refusal = requests_.refuse_unsigned(exchange.request(), now_s)) {
        return exchange.send(*refusal);
    }
    return exchange.send(find_file(page_files(), {.path = exchange.request().path, .version = version_}));
}

bool WebServer::serve_request(WebExchange& exchange, std::uint32_t now_s) {
    if (const std::optional<Answer> refusal =
            requests_.refuse_early(exchange.request(), exchange.body_length(), now_s)) {
        // The library reads the body to its end and forgets it. Without that, the browser would not see the answer.
        return exchange.send(*refusal);
    }
    if (WebRequests::reads_body(exchange.request())) {
        const WebExchange::Body body = exchange.receive_body();
        if (body == WebExchange::Body::Silent) {
            exchange.send_timeout();
        }
        if (body != WebExchange::Body::Complete) {
            return false;
        }
    }
    const bool works = exchange.send(requests_.answer(exchange.request(), now_s));
    if (exchange.request().method == Method::Post) {
        feed_.ask();  // a hold, for example, changes no setting
    }
    return works;
}

bool WebServer::admits_browser(httpd_req_t* raw) {
    const WebExchange exchange(raw, reserved::web_memory());
    requests_.take(feed_.login_rule());
    return !wifi_.is_from_setup(exchange.local_address()) &&
           requests_.admits_socket(exchange.request(), board::uptime_s());
}

bool WebServer::take_message(httpd_req_t* raw) {
    constexpr std::size_t kLongestMessage = 128;  // the longest of the page has about 20 characters
    std::array<std::uint8_t, kLongestMessage> bytes{};
    httpd_ws_frame_t frame{};
    if (httpd_ws_recv_frame(raw, &frame, 0) != ESP_OK || frame.len > bytes.size()) {
        return false;
    }
    if (frame.len == 0) {
        return true;
    }
    frame.payload = bytes.data();
    if (httpd_ws_recv_frame(raw, &frame, bytes.size()) != ESP_OK) {
        return false;
    }
    if (frame.type != HTTPD_WS_TYPE_TEXT) {
        return true;
    }
    const void* const text = bytes.data();
    requests_.take_message({static_cast<const char*>(text), frame.len});
    return httpd_ws_send_frame(raw, &frame) == ESP_OK;  // the original sends every message back
}

void WebServer::send_state() {
    std::array<int, kMostConnections> sockets{};
    std::size_t count = sockets.size();
    is_sending_planned_ = false;
    const std::string_view state = feed_.fetch(reserved::web_memory().state);
    if (httpd_get_client_list(handle_, &count, sockets.data()) != ESP_OK) {
        return;
    }
    httpd_ws_frame_t frame{};
    frame.type = HTTPD_WS_TYPE_TEXT;
    void* const text = reserved::web_memory().state.data();
    frame.payload = static_cast<std::uint8_t*>(text);
    frame.len = state.size();
    for (const int socket : std::span(sockets).first(count)) {
        if (httpd_ws_get_fd_info(handle_, socket) != HTTPD_WS_CLIENT_WEBSOCKET) {
            continue;
        }
        const BrowserWatch::Turn turn = watch_.look_at(socket, board::now_ms());
        const bool is_lost =
            turn == BrowserWatch::Turn::Send && httpd_ws_send_frame_async(handle_, socket, &frame) != ESP_OK;
        if (is_lost || turn == BrowserWatch::Turn::Close) {
            // If the browser lives, it opens a new connection. The server finds this one ended and closes it. A job for
            // that could come after the next state, and only 6 jobs have room.
            static_cast<void>(::shutdown(socket, SHUT_RDWR));
        }
    }
}

}  // namespace ot3::network
