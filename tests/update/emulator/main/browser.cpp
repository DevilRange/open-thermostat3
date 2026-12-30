#include "browser.h"

#include <esp_eth.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <lwip/sockets.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <string>

#include "ot3/board/require.h"
#include "ot3/board/time.h"

namespace ot3::test {

namespace {

std::atomic<bool> restart_wanted = false;

void say(int socket, std::string_view text) {
    (void)lwip_send(socket, text.data(), text.size(), 0);
}

/// A connection that brings a file or asks for the way back.
class SocketRequest final : public update::Upload {
public:
    SocketRequest(int socket, std::size_t bytes) : socket_(socket), bytes_(bytes) {}

    [[nodiscard]] std::size_t file_bytes() const override { return bytes_; }
    [[nodiscard]] bool removes_extras() const override { return false; }
    [[nodiscard]] update::Arrival receive(std::span<std::uint8_t> room) override {
        const auto got = lwip_recv(socket_, room.data(), std::min<std::size_t>(room.size(), 4096), 0);
        if (got > 0) {
            return {.kind = update::Arrival::Kind::Bytes, .bytes = static_cast<std::size_t>(got)};
        }
        const bool is_silent = got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
        return {.kind = is_silent ? update::Arrival::Kind::Silence : update::Arrival::Kind::Closed};
    }
    void accept(std::string_view version) override {
        say(socket_, "ok " + std::string(version) + "\n");
        is_answered_ = true;
    }
    void refuse(const update::Refusal& refusal) override {
        say(socket_, std::string(refusal.code) + " " + std::string(refusal.text) + "\n");
    }
    void finish() override { is_answered_ = true; }  // then the connection is closed
    void wait_for_answer() const {
        while (!is_answered_) {
            board::wait_ms(10);
        }
    }

private:
    int socket_;
    std::size_t bytes_;
    std::atomic<bool> is_answered_ = false;
};

[[nodiscard]] std::string first_line(int socket) {
    std::string line;
    char character = 0;
    while (line.size() < 200 && lwip_recv(socket, &character, 1, 0) == 1 && character != '\n') {
        line += character;
    }
    return line;
}

/// Waits for the look into the other slot, as /ota-state does.
[[nodiscard]] std::string state_text(update::Updater& updater) {
    for (int i = 0; i < 30 && !updater.look_for_previous(); ++i) {
        board::wait_ms(50);
    }
    const update::UpdateState state = updater.state();
    std::string text = "HTTP/1.0 200 OK\r\n\r\n" + std::string(updater.progress_text().view()) +
                       "\ninstalled=" + std::string(state.installed.version.view()) +
                       "\nprevious=" + std::string(state.previous.has_value() ? state.previous->version.view() : "") +
                       "\ntrial=" + std::to_string(state.trial_seconds_left) +
                       "\nfree=" + std::to_string(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)) +
                       "\nblock=" + std::to_string(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    if (state.last.has_value()) {
        text += "\nlast=" + std::string(state.last->from.view()) + ">" + std::string(state.last->to.view()) + ":" +
                std::to_string(static_cast<int>(state.last->outcome)) + ":" +
                std::to_string(static_cast<int>(state.last->reason));
    }
    return text + "\n";
}

/// Has the lock and the task for an order, or has said why not.
[[nodiscard]] bool takes_order(update::Updater& updater, update::LockHolder holder, int socket) {
    if (!updater.lock().try_take(holder)) {
        say(socket, "busy\n");
        return false;
    }
    if (!updater.make_ready()) {
        updater.lock().release(holder);
        say(socket, "memory\n");
        return false;
    }
    return true;
}

void answer(int socket, update::Updater& updater) {
    using update::LockHolder;
    const timeval limit{.tv_sec = 1, .tv_usec = 0};
    (void)lwip_setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
    const std::string line = first_line(socket);
    if (line.starts_with("PUT ")) {
        std::size_t bytes = 0;
        (void)std::from_chars(line.data() + 4, line.data() + line.size(), bytes);
        if (!takes_order(updater, LockHolder::File, socket)) {
            return;
        }
        SocketRequest request(socket, bytes);
        updater.receive(request);
        request.wait_for_answer();
    } else if (line.starts_with("BACK")) {
        if (!takes_order(updater, LockHolder::GoingBack, socket)) {
            return;
        }
        SocketRequest request(socket, 0);
        updater.go_back(request);
        request.wait_for_answer();
    } else if (line.starts_with("RESTART")) {
        restart_wanted = true;
        say(socket, "ok\n");
    } else {
        while (first_line(socket).size() > 1) {  // the rest of the request, up to its empty line
        }
        say(socket, state_text(updater));
    }
}

}  // namespace

bool is_restart_wanted() {
    return restart_wanted;
}

void connect_network() {
    using board::require;
    require(esp_netif_init());
    require(esp_event_loop_create_default());
    const esp_netif_config_t config = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t* const interface = esp_netif_new(&config);
    const eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    const eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    const esp_eth_config_t driver_config =
        ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_config), esp_eth_phy_new_dp83848(&phy_config));
    esp_eth_handle_t driver = nullptr;
    require(esp_eth_driver_install(&driver_config, &driver));
    require(esp_netif_attach(interface, esp_eth_new_netif_glue(driver)));
    require(esp_eth_start(driver));
}

void serve(update::Updater& updater) {
    const int listener = lwip_socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in here{};
    here.sin_family = AF_INET;
    here.sin_port = htons(80);
    here.sin_addr.s_addr = htonl(INADDR_ANY);
    (void)lwip_bind(listener, reinterpret_cast<const sockaddr*>(&here), sizeof(here));
    (void)lwip_listen(listener, 4);
    while (true) {
        const int socket = lwip_accept(listener, nullptr, nullptr);
        if (socket >= 0) {
            answer(socket, updater);
            (void)lwip_shutdown(socket, SHUT_WR);
            lwip_close(socket);
        }
    }
}

}  // namespace ot3::test
