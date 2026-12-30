#include <doctest/doctest.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "browser_watch.h"
#include "timed_send.h"

/// With connections inside the PC, which have no room, like those of a browser that is out of reach.
namespace {

using ot3::network::BrowserWatch;
using ot3::network::send_in_time;
using ot3::network::SendingTime;

std::uint32_t now_ms() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

/// Both ends of a connection: the server's and that of the browser.
class Connection {
public:
    Connection() {
        std::array<int, 2> ends{};
        REQUIRE(::socketpair(AF_UNIX, SOCK_STREAM, 0, ends.data()) == 0);
        browser = ends[0];
        server = ends[1];
    }
    ~Connection() {
        ::close(server);
        ::close(browser);
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    void fill() const {
        const std::array<char, 1000> piece{};
        while (::send(server, piece.data(), piece.size(), MSG_DONTWAIT) > 0) {
        }
    }
    [[nodiscard]] std::string read_all(std::size_t count) const {
        std::string text;
        std::array<char, 1000> piece{};
        while (text.size() < count) {
            const ssize_t got = ::recv(browser, piece.data(), piece.size(), 0);
            if (got <= 0) {
                break;
            }
            text.append(piece.data(), static_cast<std::size_t>(got));
        }
        return text;
    }

    int browser = -1;
    int server = -1;
};

constexpr std::uint32_t kLimitMs = 200;

/// One state to every browser, as WebServer::send_state() does it. Counts what happened.
struct Round {
    int sent = 0;
    int skipped = 0;
    int closed = 0;
};
Round send_state(BrowserWatch& watch, const std::vector<int>& sockets, std::uint32_t at_ms) {
    const std::string state(700, 's');
    Round round;
    for (const int socket : sockets) {
        switch (watch.look_at(socket, at_ms)) {
            case BrowserWatch::Turn::Send:
                CHECK(send_in_time(socket, state, MSG_NOSIGNAL, SendingTime(now_ms, kLimitMs)));
                ++round.sent;
                break;
            case BrowserWatch::Turn::Skip:
                ++round.skipped;
                break;
            case BrowserWatch::Turn::Close:
                ::shutdown(socket, SHUT_RDWR);
                ++round.closed;
                break;
        }
    }
    return round;
}

TEST_CASE("nobody waits for 1 and 7 browsers without room, and after 5 s they are closed") {
    for (const int stuck : {1, 7}) {
        CAPTURE(stuck);
        const std::vector<Connection> gone(static_cast<std::size_t>(stuck));
        const Connection reading;
        std::vector<int> sockets;
        for (const Connection& connection : gone) {
            connection.fill();
            sockets.push_back(connection.server);
        }
        sockets.push_back(reading.server);  // the last one, behind all that are stuck
        BrowserWatch watch;
        const std::uint32_t begin_ms = now_ms();
        std::uint32_t at_ms = 0xFFFF'F000;  // over the wrap of the milliseconds
        for (int times = 0; times < 50; ++times, at_ms += 100) {
            const Round round = send_state(watch, sockets, at_ms);
            CHECK(round.sent == 1);
            CHECK(round.skipped == stuck);
            CHECK(reading.read_all(700).size() == 700);
        }
        CHECK(now_ms() - begin_ms < 1000);  // 50 states: nothing has waited
        CHECK(send_state(watch, sockets, at_ms).closed == stuck);
        for (const Connection& connection : gone) {
            char byte = 0;
            CHECK(::recv(connection.server, &byte, 1, MSG_DONTWAIT) == 0);  // so the server finds it ended
        }
    }
}

TEST_CASE("a browser that was slow for a moment stays, and gets the newest state") {
    const Connection slow;
    slow.fill();
    BrowserWatch watch;
    CHECK(watch.look_at(slow.server, 1000) == BrowserWatch::Turn::Skip);
    CHECK(watch.look_at(slow.server, 5999) == BrowserWatch::Turn::Skip);
    std::array<char, 4096> piece{};
    while (::recv(slow.browser, piece.data(), piece.size(), MSG_DONTWAIT) > 0) {
    }
    CHECK(watch.look_at(slow.server, 6000) == BrowserWatch::Turn::Send);
    slow.fill();
    CHECK(watch.look_at(slow.server, 6100) == BrowserWatch::Turn::Skip);  // the time begins anew
    CHECK(watch.look_at(slow.server, 11'099) == BrowserWatch::Turn::Skip);
    CHECK(watch.look_at(slow.server, 11'100) == BrowserWatch::Turn::Close);
}

TEST_CASE("connections that ended while they were full do not use up the list") {
    BrowserWatch watch;
    for (std::uint32_t second = 0; second < 20; ++second) {
        const Connection connection;
        connection.fill();
        const int own_number = ::fcntl(connection.server, F_DUPFD, 100 + static_cast<int>(second));
        CHECK(watch.look_at(own_number, second * 1000) == BrowserWatch::Turn::Skip);
        ::close(own_number);
    }
    const Connection last;
    last.fill();
    CHECK(watch.look_at(last.server, 20'000) == BrowserWatch::Turn::Skip);
    CHECK(watch.look_at(last.server, 25'000) == BrowserWatch::Turn::Close);
}

TEST_CASE("a browser that takes an answer in very small pieces does not hold up the others for long") {
    const Connection slow;
    slow.fill();
    std::atomic<bool> is_over = false;
    std::thread reader([&] {  // it would take 5 s and more
        std::array<char, 100> piece{};
        for (int times = 0; times < 500 && !is_over; ++times) {
            static_cast<void>(::recv(slow.browser, piece.data(), piece.size(), MSG_DONTWAIT));
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    });
    const std::string file(500'000, 'f');
    const std::uint32_t begin_ms = now_ms();
    CHECK_FALSE(send_in_time(slow.server, file, MSG_NOSIGNAL, SendingTime(now_ms, kLimitMs)));
    CHECK(now_ms() - begin_ms < 5 * kLimitMs);  // Linux begins its own waiting time anew once
    is_over = true;
    reader.join();
}

TEST_CASE("a large file arrives whole although it goes out in many pieces") {
    const Connection connection;
    std::string file(300'000, 'f');
    file.back() = 'e';
    std::string received;
    std::thread reader([&] { received = connection.read_all(file.size()); });
    CHECK(send_in_time(connection.server, file, MSG_NOSIGNAL, SendingTime(now_ms, 10'000)));
    reader.join();
    CHECK(received == file);
}

TEST_CASE("the time that is left, also over the wrap of the milliseconds") {
    static std::uint32_t clock_ms = 0;
    clock_ms = 0xFFFF'FF00;
    const SendingTime time([] { return clock_ms; }, 1000);
    CHECK(time.left_ms() == 1000);
    clock_ms += 999;
    CHECK(time.left_ms() == 1);
    clock_ms += 1;
    CHECK(time.left_ms() == 0);
    clock_ms += 5000;
    CHECK(time.left_ms() == 0);
}

}  // namespace
