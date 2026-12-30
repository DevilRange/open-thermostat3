#pragma once
// Declared only: no program on the PC has this web server. It lets the PC compilers and clang-tidy read
// firmware/components/network/server.
#include <sys/types.h>

#include <cstddef>
#include <cstdint>

#include "esp_err.h"
using httpd_handle_t = void*;
enum httpd_method_t { HTTP_DELETE = 0, HTTP_GET = 1, HTTP_POST = 3 };
#define HTTPD_SOCK_ERR_FAIL (-1)
#define HTTPD_SOCK_ERR_TIMEOUT (-3)
struct httpd_req {
    httpd_handle_t handle;
    int method;
    char uri[513];
    std::size_t content_len;
};
using httpd_req_t = httpd_req;
using httpd_free_ctx_fn_t = void (*)(void* context);
using httpd_open_func_t = esp_err_t (*)(httpd_handle_t server, int socket);
using httpd_uri_match_func_t = bool (*)(const char* pattern, const char* address, std::size_t length);
using httpd_send_func_t = int (*)(httpd_handle_t server, int socket, const char* data, std::size_t length, int flags);
using httpd_work_fn_t = void (*)(void* argument);
struct httpd_config_t {
    std::size_t stack_size;
    std::uint16_t max_open_sockets;
    bool lru_purge_enable;
    std::uint16_t recv_wait_timeout;
    std::uint16_t send_wait_timeout;
    void* global_user_ctx;
    httpd_free_ctx_fn_t global_user_ctx_free_fn;
    httpd_open_func_t open_fn;
    httpd_uri_match_func_t uri_match_fn;
};
#define HTTPD_DEFAULT_CONFIG() \
    httpd_config_t {}
struct httpd_uri_t {
    const char* uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t* request);
    void* user_ctx;
    bool is_websocket;
    esp_err_t (*ws_pre_handshake_cb)(httpd_req_t* request);
    esp_err_t (*ws_post_handshake_cb)(httpd_req_t* request);
};
enum httpd_ws_type_t { HTTPD_WS_TYPE_CONTINUE = 0, HTTPD_WS_TYPE_TEXT = 1 };
enum httpd_ws_client_info_t { HTTPD_WS_CLIENT_INVALID, HTTPD_WS_CLIENT_HTTP, HTTPD_WS_CLIENT_WEBSOCKET };
struct httpd_ws_frame_t {
    bool final;
    bool fragmented;
    httpd_ws_type_t type;
    std::uint8_t* payload;
    std::size_t len;
};
esp_err_t httpd_start(httpd_handle_t* server, const httpd_config_t* config);
esp_err_t httpd_register_uri_handler(httpd_handle_t server, const httpd_uri_t* route);
bool httpd_uri_match_wildcard(const char* pattern, const char* address, std::size_t length);
void* httpd_get_global_user_ctx(httpd_handle_t server);
esp_err_t httpd_get_client_list(httpd_handle_t server, std::size_t* count, int* sockets);
esp_err_t httpd_queue_work(httpd_handle_t server, httpd_work_fn_t work, void* argument);
esp_err_t httpd_sess_set_send_override(httpd_handle_t server, int socket, httpd_send_func_t send);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t* request, const char* name, char* target, std::size_t size);
std::size_t httpd_req_get_hdr_value_len(httpd_req_t* request, const char* name);
int httpd_req_to_sockfd(httpd_req_t* request);
int httpd_req_recv(httpd_req_t* request, char* target, std::size_t size);
esp_err_t httpd_req_get_url_query_str(httpd_req_t* request, char* target, std::size_t size);
esp_err_t httpd_query_key_value(const char* query, const char* key, char* target, std::size_t size);
esp_err_t httpd_req_async_handler_begin(httpd_req_t* request, httpd_req_t** copy);
esp_err_t httpd_req_async_handler_complete(httpd_req_t* copy);
esp_err_t httpd_resp_set_hdr(httpd_req_t* request, const char* name, const char* value);
esp_err_t httpd_resp_set_status(httpd_req_t* request, const char* status);
esp_err_t httpd_resp_set_type(httpd_req_t* request, const char* type);
esp_err_t httpd_resp_send(httpd_req_t* request, const char* data, ssize_t length);
esp_err_t httpd_ws_recv_frame(httpd_req_t* request, httpd_ws_frame_t* frame, std::size_t longest);
esp_err_t httpd_ws_send_frame(httpd_req_t* request, httpd_ws_frame_t* frame);
esp_err_t httpd_ws_send_frame_async(httpd_handle_t server, int socket, httpd_ws_frame_t* frame);
httpd_ws_client_info_t httpd_ws_get_fd_info(httpd_handle_t server, int socket);
