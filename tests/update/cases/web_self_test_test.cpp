// The request that a new version sends to its own web server before it is confirmed (F08, section 5, point 3), over
// real sockets of the PC.
#include "web_self_test.h"

#include <arpa/inet.h>
#include <doctest/doctest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "sim/network.h"

namespace {

using ot3::update::is_web_server_answering;
using ot3::update_test::simulated_network;

constexpr std::uint16_t kWebPort = 80;

/// Listens on a free port of the PC and takes one connection.
class Server {
public:
    enum class End : std::uint8_t { Closes, StaysSilent };

    Server(std::string_view answer, End end) : listener_(::socket(AF_INET, SOCK_STREAM, 0)) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t length = sizeof(address);
        REQUIRE(::bind(listener_, reinterpret_cast<const sockaddr*>(&address), length) == 0);
        REQUIRE(::listen(listener_, 1) == 0);
        REQUIRE(::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length) == 0);
        simulated_network().port = ntohs(address.sin_port);
        thread_ = std::thread([this, answer = std::string(answer), end] { serve(answer, end); });
    }
    ~Server() {
        thread_.join();
        ::close(listener_);
    }
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    Server(Server&&) = delete;
    Server& operator=(Server&&) = delete;

private:
    void serve(const std::string& answer, End end) const {
        const int connection = ::accept(listener_, nullptr, nullptr);
        std::array<char, 256> question{};
        (void)::recv(connection, question.data(), question.size(), 0);
        for (const char character : answer) {  // in pieces as small as they can be
            (void)::send(connection, &character, 1, MSG_NOSIGNAL);
        }
        if (end == End::StaysSilent) {
            (void)::recv(connection, question.data(), question.size(), 0);  // until the other side gives up
        }
        ::close(connection);
    }

    int listener_;
    std::thread thread_;
};

bool ask(std::string_view answer, Server::End end) {
    const Server server(answer, end);
    return is_web_server_answering();
}

}  // namespace

TEST_CASE("web self-test: any answer of a web server will do") {
    simulated_network().own_address = inet_addr("192.0.2.7");
    CHECK(ask("HTTP/1.1 200 OK\r\n\r\n{}", Server::End::Closes));
    CHECK(ask("HTTP/1.1 401 Unauthorized\r\n\r\n", Server::End::StaysSilent));
    CHECK(simulated_network().asked_address == inet_addr("192.0.2.7"));
    CHECK(simulated_network().asked_port == kWebPort);
}

TEST_CASE("web self-test: without an address in the network, the device itself") {
    for (const std::optional<std::uint32_t> address : {std::optional<std::uint32_t>(), std::optional(0U)}) {
        simulated_network().own_address = address;
        CHECK(ask("HTTP/1.1 200 OK\r\n\r\n", Server::End::Closes));
        CHECK(simulated_network().asked_address == htonl(INADDR_LOOPBACK));
    }
}

TEST_CASE("web self-test: no server, another one, or one that hangs") {
    simulated_network().own_address = 0;
    CHECK_FALSE(ask("", Server::End::Closes));
    CHECK_FALSE(ask("HTT", Server::End::Closes));
    CHECK_FALSE(ask("SSH-2.0-x\r\n", Server::End::Closes));
    // The port of the last one is closed by now.
    CHECK_FALSE(is_web_server_answering());

    const auto begin = std::chrono::steady_clock::now();
    CHECK_FALSE(ask("", Server::End::StaysSilent));
    CHECK(std::chrono::steady_clock::now() - begin < std::chrono::seconds(10));  // 1 s; the watchdog waits for 30 s
}
