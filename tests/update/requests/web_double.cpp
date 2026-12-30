#include "web_double.h"

#include <lwip/sockets.h>

#include <algorithm>
#include <string_view>
#include <utility>

using ot3::update_test::web;

namespace ot3::update_test {

WebDouble& web() {
    static WebDouble instance;
    return instance;
}

void begin_request(const std::string& address, std::string body, std::size_t length) {
    web() = {};
    web().body = std::move(body);
    web().request.uri[address.copy(std::data(web().request.uri), sizeof(web().request.uri) - 1)] = '\0';
    web().request.content_len = length;
    web().left = length;
}

void begin_second_request(const std::string& address, std::string body, std::size_t length) {
    WebDouble::Earlier earlier{.copy = std::move(web().copy), .body = std::move(web().body), .left = web().left};
    const std::uint32_t now_ms = web().now_ms;
    begin_request(address, std::move(body), length);
    web().earlier = std::move(earlier);
    web().now_ms = now_ms;
}

}  // namespace ot3::update_test

namespace {

void let_pass(std::uint32_t milliseconds) {
    web().now_ms += milliseconds;
    if (web().wait) {
        web().wait(milliseconds);
    }
}

}  // namespace

int httpd_req_to_sockfd(httpd_req_t* /*request*/) {
    return -1;
}

int lwip_shutdown(int /*socket*/, int /*how*/) {
    ++web().cut_connections;
    return 0;
}

int httpd_req_recv(httpd_req_t* request, char* target, std::size_t size) {
    const bool is_earlier = web().earlier.has_value() && request == web().earlier->copy.get();
    const bool may_read = is_earlier || web().copy == nullptr || request == web().copy.get();
    std::string& body = is_earlier ? web().earlier->body : web().body;
    std::size_t& left = is_earlier ? web().earlier->left : web().left;
    if (!may_read || left == 0) {
        return 0;
    }
    if (body.empty()) {
        if (web().closes_after_body) {
            return 0;
        }
        let_pass(web().silence_ms);
        return HTTPD_SOCK_ERR_TIMEOUT;
    }
    const std::size_t length = std::min({size, left, body.size(), web().most_at_once});
    std::copy_n(body.begin(), length, target);
    body.erase(0, length);
    left -= length;
    let_pass(web().pause_ms);
    return static_cast<int>(length);
}

esp_err_t httpd_resp_set_status(httpd_req_t* /*request*/, const char* status) {
    web().status = status;
    return ESP_OK;
}
esp_err_t httpd_resp_set_type(httpd_req_t* /*request*/, const char* type) {
    web().type = type;
    return ESP_OK;
}
esp_err_t httpd_resp_set_hdr(httpd_req_t* /*request*/, const char* /*name*/, const char* /*value*/) {
    return ESP_OK;
}
esp_err_t httpd_resp_send(httpd_req_t* /*request*/, const char* data, ssize_t length) {
    web().text.assign(data, static_cast<std::size_t>(length));
    ++web().answers;
    if (web().hears) {
        web().hears(web().text);
    }
    return ESP_OK;
}

esp_err_t httpd_req_get_url_query_str(httpd_req_t* request, char* target, std::size_t size) {
    const std::string_view address = std::data(request->uri);
    const std::size_t mark = address.find('?');
    if (mark == std::string_view::npos || address.size() - mark > size) {
        return ESP_FAIL;
    }
    target[address.copy(target, size - 1, mark + 1)] = '\0';
    return ESP_OK;
}
esp_err_t httpd_query_key_value(const char* query, const char* key, char* target, std::size_t size) {
    std::string_view rest = query;
    while (!rest.empty()) {
        const std::string_view pair = rest.substr(0, rest.find('&'));
        rest.remove_prefix(std::min(pair.size() + 1, rest.size()));
        const std::size_t equals = pair.find('=');
        if (equals != std::string_view::npos && pair.substr(0, equals) == key) {
            const std::string_view value = pair.substr(equals + 1);
            target[value.copy(target, size - 1)] = '\0';
            return value.size() < size ? ESP_OK : ESP_FAIL;
        }
    }
    return ESP_FAIL;
}

esp_err_t httpd_req_async_handler_begin(httpd_req_t* request, httpd_req_t** copy) {
    if (!web().has_memory) {
        return ESP_FAIL;
    }
    web().copy = std::make_unique<httpd_req_t>(*request);
    *copy = web().copy.get();
    return ESP_OK;
}
esp_err_t httpd_req_async_handler_complete(httpd_req_t* copy) {
    const bool is_earlier = web().earlier.has_value() && copy == web().earlier->copy.get();
    std::unique_ptr<httpd_req_t>& known = is_earlier ? web().earlier->copy : web().copy;
    if (copy != known.get()) {
        return ESP_FAIL;
    }
    known.reset();
    ++web().completed;
    if (web().gets_back) {
        web().gets_back();
    }
    return ESP_OK;
}
