#include "web_library_double.h"

#include <esp_random.h>
#include <freertos/semphr.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <array>
#include <string_view>

#include "ot3/board/time.h"
#include "page_table.h"

using ot3::test::web_library;

namespace ot3::test {

WebLibrary& web_library() {
    static WebLibrary instance;
    return instance;
}

}  // namespace ot3::test

// One request
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t* /*request*/, const char* name, char* target, std::size_t size) {
    const auto header = web_library().headers.find(name);
    if (header == web_library().headers.end()) {
        return ESP_FAIL;
    }
    target[header->second.copy(target, size - 1)] = '\0';
    return ESP_OK;
}
std::size_t httpd_req_get_hdr_value_len(httpd_req_t* /*request*/, const char* name) {
    const auto header = web_library().headers.find(name);
    return header == web_library().headers.end() ? 0 : header->second.size();
}
int httpd_req_to_sockfd(httpd_req_t* /*request*/) {
    return web_library().socket;
}
int httpd_req_recv(httpd_req_t* /*request*/, char* target, std::size_t size) {
    auto& library = web_library();
    ++library.reads;
    if (library.sent.empty()) {
        library.now_ms += 5000;
        return library.breaks_off ? HTTPD_SOCK_ERR_FAIL : HTTPD_SOCK_ERR_TIMEOUT;
    }
    const std::size_t length = std::min({size, library.sent.size(), library.most_at_once});
    std::copy_n(library.sent.begin(), length, target);
    library.sent.erase(0, length);
    return static_cast<int>(length);
}
esp_err_t httpd_resp_set_hdr(httpd_req_t* /*request*/, const char* name, const char* value) {
    if (std::string_view(name) == "Location") {
        web_library().location = value;
    } else if (std::string_view(name) == "Set-Cookie") {
        web_library().cookie = value;
    }
    return ESP_OK;
}
esp_err_t httpd_resp_set_status(httpd_req_t* /*request*/, const char* status) {
    web_library().status = status;
    return ESP_OK;
}
esp_err_t httpd_resp_set_type(httpd_req_t* /*request*/, const char* /*type*/) {
    return ESP_OK;
}
esp_err_t httpd_resp_send(httpd_req_t* /*request*/, const char* data, ssize_t length) {
    web_library().text.assign(data == nullptr ? "" : data, static_cast<std::size_t>(length));
    return ESP_OK;
}

// The server
esp_err_t httpd_start(httpd_handle_t* server, const httpd_config_t* config) {
    auto& library = web_library();
    ++library.starts;
    if (!library.can_start) {
        return ESP_FAIL;
    }
    library.context = config->global_user_ctx;
    *server = &library;
    return ESP_OK;
}
esp_err_t httpd_register_uri_handler(httpd_handle_t /*server*/, const httpd_uri_t* route) {
    web_library().routes.push_back(*route);
    return ESP_OK;
}
bool httpd_uri_match_wildcard(const char* /*pattern*/, const char* /*address*/, std::size_t /*length*/) {
    return true;
}
void* httpd_get_global_user_ctx(httpd_handle_t /*server*/) {
    return web_library().context;
}
esp_err_t httpd_get_client_list(httpd_handle_t /*server*/, std::size_t* count, int* /*sockets*/) {
    *count = 0;
    return ESP_OK;
}
esp_err_t httpd_queue_work(httpd_handle_t /*server*/, httpd_work_fn_t work, void* argument) {
    work(argument);
    return ESP_OK;
}
esp_err_t httpd_sess_set_send_override(httpd_handle_t /*server*/, int /*socket*/, httpd_send_func_t /*send*/) {
    return ESP_OK;
}
esp_err_t httpd_ws_recv_frame(httpd_req_t* /*request*/, httpd_ws_frame_t* /*frame*/, std::size_t /*longest*/) {
    return ESP_FAIL;
}
esp_err_t httpd_ws_send_frame(httpd_req_t* /*request*/, httpd_ws_frame_t* /*frame*/) {
    return ESP_FAIL;
}
esp_err_t httpd_ws_send_frame_async(httpd_handle_t /*server*/, int /*socket*/, httpd_ws_frame_t* /*frame*/) {
    return ESP_FAIL;
}
httpd_ws_client_info_t httpd_ws_get_fd_info(httpd_handle_t /*server*/, int /*socket*/) {
    return HTTPD_WS_CLIENT_INVALID;
}

// What else the server uses. No password is compared here: tests/network/sign_in_test.cpp does that.
void esp_fill_random(void* target, std::size_t length) {
    std::fill_n(static_cast<unsigned char*>(target), length, static_cast<unsigned char>(0x5A));
}
void mbedtls_sha256_init(mbedtls_sha256_context* context) {
    *context = {};
}
int mbedtls_sha256_starts(mbedtls_sha256_context* /*context*/, int /*is_224*/) {
    return 0;
}
int mbedtls_sha256_update(mbedtls_sha256_context* /*context*/, const unsigned char* /*data*/, std::size_t /*length*/) {
    return 0;
}
int mbedtls_sha256_finish(mbedtls_sha256_context* /*context*/, unsigned char* /*digest*/) {
    return 0;
}
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* memory) {
    return memory;
}
BaseType_t xSemaphoreTake(SemaphoreHandle_t /*mutex*/, TickType_t /*wait*/) {
    return pdTRUE;  // there is one task
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t /*mutex*/) {
    return pdTRUE;
}

namespace ot3::board {
std::uint32_t now_ms() {
    return web_library().now_ms;
}
std::uint32_t uptime_s() {
    return web_library().now_ms / 1000;
}
void wait_ms(std::uint32_t duration_ms) {
    web_library().now_ms += duration_ms;
}
}  // namespace ot3::board

namespace ot3::network {
std::span<const PageFile> page_files() {
    static constexpr std::array<PageFile, 2> kFiles = {{{.name = "index.html"}, {.name = "setup.html"}}};
    return kFiles;
}
}  // namespace ot3::network
