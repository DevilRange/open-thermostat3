// Simulated TCP connections and HTTP client of ESP-IDF, as far as the firmware uses them. The client reads as the real
// one does (esp_http_client.c of 5.5.5): it goes on as long as bytes come, and its time limit begins anew with each.
#include <esp_http_client.h>
#include <esp_transport.h>
#include <esp_transport_tcp.h>

#include <algorithm>
#include <charconv>
#include <deque>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "sim/http_server.h"
#include "sim/kernel.h"

using ot3::sim::HttpServer;
using ot3::sim::Kernel;

namespace {

/// One connection to the server: the bytes come in when their time has come.
class Connection {
public:
    explicit Connection(HttpServer::Answer answer) : answer_(std::move(answer)) {
        ++HttpServer::current().open_connections;
        next_ms_ = Kernel::current().now_ms();
        plan();
    }
    ~Connection() { --HttpServer::current().open_connections; }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) = delete;
    Connection& operator=(Connection&&) = delete;

    /// 1: something is there, also the end; 0: nothing in this time.
    int wait(int longest_ms) {
        const double end_ms = Kernel::current().now_ms() + longest_ms;
        arrive();
        while (waiting_.empty() && !has_closed() && Kernel::current().now_ms() < end_ms) {
            Kernel::current().sleep_ms(1);
            arrive();
        }
        return waiting_.empty() && !has_closed() ? 0 : 1;
    }
    int take(char* target, int length) {
        const auto count = std::min(waiting_.size(), static_cast<std::size_t>(length));
        std::copy_n(waiting_.begin(), count, target);
        waiting_.erase(waiting_.begin(), waiting_.begin() + static_cast<std::ptrdiff_t>(count));
        return count == 0 ? ERR_TCP_TRANSPORT_CONNECTION_CLOSED_BY_FIN : static_cast<int>(count);
    }

private:
    [[nodiscard]] bool has_more() const { return next_ < answer_.pieces.size() || !answer_.repeated.empty(); }
    [[nodiscard]] bool has_closed() const { return !has_more() && answer_.closes; }
    void plan() {
        if (has_more()) {
            next_ms_ +=
                next_ < answer_.pieces.size() ? answer_.pieces[next_].after_ms : std::max(answer_.repeats_every_ms, 1U);
        }
    }
    void arrive() {
        while (has_more() && Kernel::current().now_ms() >= next_ms_) {
            const std::string& bytes = next_ < answer_.pieces.size() ? answer_.pieces[next_].bytes : answer_.repeated;
            waiting_.insert(waiting_.end(), bytes.begin(), bytes.end());
            ++next_;
            plan();
        }
    }

    HttpServer::Answer answer_;
    std::deque<char> waiting_;
    std::size_t next_ = 0;
    double next_ms_ = 0;
};

HttpServer* current_server = nullptr;

}  // namespace

struct esp_transport_item_t {
    connect_func connect = nullptr;
    io_read_func read = nullptr;
    io_func write = nullptr;
    trans_func close = nullptr;
    poll_func poll_read = nullptr;
    poll_func poll_write = nullptr;
    trans_func destroy = nullptr;
    void* data = nullptr;
    std::unique_ptr<Connection> line;  // only of the one by esp_transport_tcp_init()
};

struct esp_http_client {
    esp_http_client_config_t config{};
    std::string url;
    std::string head;
    std::string rest;  // of the body, came with the head
    int status = -1;
    std::int64_t length = 0;
    std::int64_t received = 0;
    bool ends_with_connection = false;
    bool has_ended = false;
};

namespace ot3::sim {

HttpServer::HttpServer() {
    current_server = this;
}
HttpServer::~HttpServer() {
    current_server = nullptr;
}
HttpServer& HttpServer::current() {
    if (current_server == nullptr) {
        throw std::logic_error("the unit asks a server, and the test has none");
    }
    return *current_server;
}

HttpServer::Answer HttpServer::with(int status, std::string_view body) {
    Answer answer;
    answer.pieces.push_back({.after_ms = 0,
                             .bytes = "HTTP/1.1 " + std::to_string(status) +
                                      " Text\r\nContent-Type: application/json\r\nContent-Length: " +
                                      std::to_string(body.size()) + "\r\n\r\n" + std::string(body)});
    return answer;
}

}  // namespace ot3::sim

esp_transport_handle_t esp_transport_init() {
    return new esp_transport_item_t;  // NOLINT(cppcoreguidelines-owning-memory): as the C function
}

esp_transport_handle_t esp_transport_tcp_init() {
    esp_transport_handle_t const tcp = esp_transport_init();
    tcp->connect = [](esp_transport_handle_t t, const char* host, int /*port*/, int timeout_ms) {
        HttpServer& server = HttpServer::current();
        server.hosts.emplace_back(host);
        const HttpServer::Answer answer = server.answer;
        const auto needed_ms = static_cast<int>(answer.connects_after_ms);
        Kernel::current().sleep_ms(static_cast<std::uint32_t>(std::min(needed_ms, timeout_ms)));
        if (!answer.is_there || needed_ms > timeout_ms) {
            return -1;
        }
        t->line = std::make_unique<Connection>(answer);
        return 0;
    };
    tcp->poll_read = [](esp_transport_handle_t t, int timeout_ms) { return t->line ? t->line->wait(timeout_ms) : -1; };
    tcp->read = [](esp_transport_handle_t t, char* buffer, int len, int timeout_ms) {
        if (t->line == nullptr) {
            return static_cast<int>(ERR_TCP_TRANSPORT_CONNECTION_FAILED);
        }
        return t->line->wait(timeout_ms) == 0 ? static_cast<int>(ERR_TCP_TRANSPORT_CONNECTION_TIMEOUT)
                                              : t->line->take(buffer, len);
    };
    tcp->write = [](esp_transport_handle_t /*t*/, const char* buffer, int len, int /*timeout_ms*/) {
        HttpServer::current().requests.emplace_back(buffer, static_cast<std::size_t>(len));
        return len;
    };
    tcp->poll_write = [](esp_transport_handle_t /*t*/, int /*timeout_ms*/) { return 1; };
    tcp->close = [](esp_transport_handle_t t) {
        t->line.reset();
        return 0;
    };
    return tcp;
}

esp_err_t esp_transport_destroy(esp_transport_handle_t t) {
    delete t;  // NOLINT(cppcoreguidelines-owning-memory): as the C function
    return ESP_OK;
}
int esp_transport_connect(esp_transport_handle_t t, const char* host, int port, int timeout_ms) {
    return t->connect(t, host, port, timeout_ms);
}
int esp_transport_read(esp_transport_handle_t t, char* buffer, int len, int timeout_ms) {
    return t->read(t, buffer, len, timeout_ms);
}
int esp_transport_write(esp_transport_handle_t t, const char* buffer, int len, int timeout_ms) {
    return t->write(t, buffer, len, timeout_ms);
}
int esp_transport_poll_read(esp_transport_handle_t t, int timeout_ms) {
    return t->poll_read(t, timeout_ms);
}
int esp_transport_poll_write(esp_transport_handle_t t, int timeout_ms) {
    return t->poll_write(t, timeout_ms);
}
int esp_transport_close(esp_transport_handle_t t) {
    return t->close(t);
}
void* esp_transport_get_context_data(esp_transport_handle_t t) {
    return t->data;
}
esp_err_t esp_transport_set_context_data(esp_transport_handle_t t, void* data) {
    t->data = data;
    return ESP_OK;
}
esp_err_t esp_transport_set_func(esp_transport_handle_t t, connect_func connect, io_read_func read, io_func write,
                                 trans_func close, poll_func poll_read, poll_func poll_write, trans_func destroy) {
    t->connect = connect;
    t->read = read;
    t->write = write;
    t->close = close;
    t->poll_read = poll_read;
    t->poll_write = poll_write;
    t->destroy = destroy;
    return ESP_OK;
}

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t* config) {
    auto* const client = new esp_http_client;  // NOLINT(cppcoreguidelines-owning-memory): as the C function
    client->config = *config;
    client->url = config->url;
    return client;
}

esp_err_t esp_http_client_open(esp_http_client_handle_t client, int /*write_len*/) {
    constexpr std::string_view kScheme = "http://";
    if (!client->url.starts_with(kScheme)) {
        return ESP_FAIL;
    }
    const std::size_t path = client->url.find('/', kScheme.size());
    const std::string host = client->url.substr(kScheme.size(), path - kScheme.size());
    if (esp_transport_connect(client->config.transport, host.c_str(), 80, client->config.timeout_ms) < 0) {
        return ESP_FAIL;
    }
    const std::string request = "GET " + client->url.substr(path) +
                                " HTTP/1.1\r\nUser-Agent: ESP32 HTTP Client/1.0\r\nHost: " + host + "\r\n\r\n";
    if (request.size() > static_cast<std::size_t>(client->config.buffer_size_tx)) {
        return ESP_FAIL;
    }
    return esp_transport_write(client->config.transport, request.data(), static_cast<int>(request.size()),
                               client->config.timeout_ms) > 0
               ? ESP_OK
               : ESP_FAIL;
}

std::int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client) {
    constexpr std::int64_t kAgain = 0x7007;
    std::string buffer(static_cast<std::size_t>(client->config.buffer_size), '\0');
    std::size_t end = std::string::npos;
    while ((end = client->head.find("\r\n\r\n")) == std::string::npos) {
        const int count = esp_transport_read(client->config.transport, buffer.data(), client->config.buffer_size,
                                             client->config.timeout_ms);
        if (count <= 0) {
            return count == 0 ? -kAgain : -1;
        }
        client->head.append(buffer, 0, static_cast<std::size_t>(count));
    }
    client->rest = client->head.substr(end + 4);
    client->head.resize(end);
    std::from_chars(client->head.data() + 9, client->head.data() + 12, client->status);
    constexpr std::string_view kLength = "Content-Length: ";
    const std::size_t length = client->head.find(kLength);
    client->ends_with_connection = length == std::string::npos;
    if (!client->ends_with_connection) {
        std::from_chars(client->head.data() + length + kLength.size(), client->head.data() + client->head.size(),
                        client->length);
    }
    return client->length;
}

int esp_http_client_read(esp_http_client_handle_t client, char* buffer, int len) {
    constexpr int kAgain = 0x7007;
    const auto wanted = static_cast<std::size_t>(len);
    std::size_t have = std::min(client->rest.size(), wanted);
    std::copy_n(client->rest.begin(), have, buffer);
    client->rest.erase(0, have);
    client->received += static_cast<std::int64_t>(have);
    while (have < wanted && !esp_http_client_is_complete_data_received(client)) {
        const int count = esp_transport_read(client->config.transport, buffer + have, static_cast<int>(wanted - have),
                                             client->config.timeout_ms);
        if (count <= 0) {
            client->has_ended = client->has_ended || count == ERR_TCP_TRANSPORT_CONNECTION_CLOSED_BY_FIN;
            if (have > 0) {
                break;
            }
            if (count == ERR_TCP_TRANSPORT_CONNECTION_TIMEOUT) {
                return -kAgain;
            }
            return esp_http_client_is_complete_data_received(client) ? 0 : ESP_FAIL;
        }
        have += static_cast<std::size_t>(count);
        client->received += count;
    }
    return static_cast<int>(have);
}

bool esp_http_client_is_complete_data_received(esp_http_client_handle_t client) {
    return client->ends_with_connection ? client->has_ended : client->received >= client->length;
}
int esp_http_client_get_status_code(esp_http_client_handle_t client) {
    return client->status;
}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client) {
    esp_transport_close(client->config.transport);
    delete client;  // NOLINT(cppcoreguidelines-owning-memory): as the C function
    return ESP_OK;
}
