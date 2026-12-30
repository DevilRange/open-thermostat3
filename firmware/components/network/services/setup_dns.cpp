#include <esp_attr.h>
#include <esp_log.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cstdint>
#include <span>

#include "captive_dns.h"
#include "wifi_driver.h"

namespace ot3::network {

namespace {

constexpr int kNoSocket = -1;

struct DnsSocket {
    int number = kNoSocket;
    bool was_opened = false;  ///< since the portal opened; not tried again if it failed
};
DnsSocket& dns() {
    static DnsSocket instance;
    return instance;
}

int open_socket() {
    constexpr std::uint16_t kPort = 53;
    const int number = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(kPort);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    const void* const generic = &address;
    if (number >= 0 && bind(number, static_cast<const sockaddr*>(generic), sizeof(address)) == 0) {
        return number;
    }
    ESP_LOGE("dns", "port 53 cannot be used");  // the page can still be opened by its address
    if (number >= 0) {
        static_cast<void>(close(number));
    }
    return kNoSocket;
}

/// False if none is waiting.
bool answer_one(int number, const Ipv4& unit) {
    // Too large for the stack of the main loop.
    EXT_RAM_BSS_ATTR static std::array<std::uint8_t, kLongestDnsQuestion> question;
    EXT_RAM_BSS_ATTR static std::array<std::uint8_t, kLongestDnsAnswer> answer;
    sockaddr_storage sender{};
    socklen_t sender_size = sizeof(sender);
    void* const generic = &sender;
    const ssize_t length =
        recvfrom(number, question.data(), question.size(), MSG_DONTWAIT, static_cast<sockaddr*>(generic), &sender_size);
    if (length < 0) {
        return false;
    }
    const std::size_t size = answer_dns(std::span(question).first(static_cast<std::size_t>(length)), unit, answer);
    if (size > 0) {  // one that gets lost is asked for again
        static_cast<void>(
            sendto(number, answer.data(), size, MSG_DONTWAIT, static_cast<const sockaddr*>(generic), sender_size));
    }
    return true;
}

}  // namespace

void serve_setup_dns(const Ipv4& address) {
    constexpr int kMostInAPass = 8;
    if (!dns().was_opened) {
        dns() = {.number = open_socket(), .was_opened = true};
    }
    for (int count = 0; count < kMostInAPass && dns().number != kNoSocket; ++count) {
        if (!answer_one(dns().number, address)) {
            break;
        }
    }
}

void close_setup_dns() {
    if (dns().number != kNoSocket) {
        static_cast<void>(close(dns().number));
    }
    dns() = {};
}

}  // namespace ot3::network
