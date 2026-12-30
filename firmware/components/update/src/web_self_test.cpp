#include "web_self_test.h"

#include <esp_netif.h>
#include <lwip/sockets.h>

#include <array>
#include <cstdint>
#include <string_view>

namespace ot3::update {

namespace {

constexpr std::uint16_t kPort = 80;
constexpr std::string_view kQuestion = "GET /ota-progress HTTP/1.0\r\n\r\n";
constexpr std::string_view kAnswer = "HTTP/1.";  // any answer will do, also "401: sign in first"

class Socket {
public:
    Socket() : number_(lwip_socket(AF_INET, SOCK_STREAM, 0)) {}
    ~Socket() {
        if (number_ >= 0) {
            lwip_close(number_);
        }
    }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&&) = delete;
    Socket& operator=(Socket&&) = delete;

    [[nodiscard]] int number() const { return number_; }

private:
    int number_;
};

/// The address in the home network. Without one: that of the device itself.
[[nodiscard]] std::uint32_t own_address() {
    esp_netif_ip_info_t address{};
    esp_netif_t* const interface = esp_netif_get_default_netif();
    if (interface != nullptr && esp_netif_get_ip_info(interface, &address) == ESP_OK && address.ip.addr != 0) {
        return address.ip.addr;
    }
    return htonl(INADDR_LOOPBACK);
}

[[nodiscard]] bool has_answered(int socket) {
    std::array<char, kAnswer.size()> begin{};
    std::size_t length = 0;
    while (length < begin.size()) {
        const auto got = lwip_recv(socket, &begin.at(length), begin.size() - length, 0);
        if (got <= 0) {
            return false;
        }
        length += static_cast<std::size_t>(got);
    }
    return std::string_view(begin.data(), begin.size()) == kAnswer;
}

}  // namespace

bool is_web_server_answering() {
    const Socket socket;
    if (socket.number() < 0) {
        return false;
    }
    const timeval limit{.tv_sec = 1, .tv_usec = 0};
    sockaddr_in server{};
    server.sin_family = AF_INET;
    server.sin_port = htons(kPort);
    server.sin_addr.s_addr = own_address();
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): sockets take every kind of address in this form
    const auto* const address = reinterpret_cast<const sockaddr*>(&server);
    return lwip_setsockopt(socket.number(), SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit)) == 0 &&
           lwip_setsockopt(socket.number(), SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit)) == 0 &&
           lwip_connect(socket.number(), address, sizeof(server)) == 0 &&
           lwip_send(socket.number(), kQuestion.data(), kQuestion.size(), 0) ==
               static_cast<ssize_t>(kQuestion.size()) &&
           has_answered(socket.number());
}

}  // namespace ot3::update
