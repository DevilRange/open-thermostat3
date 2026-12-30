#include "ot3/update/request_rules.h"

#include <algorithm>

namespace ot3::update {

namespace {

constexpr Refusal kForeign{"foreign", 403, "Open this page by the thermostat's address in your own network."};
constexpr Refusal kNoStream{"type", 415, "Send this with Content-Type: application/octet-stream."};
constexpr Refusal kNoJson{"type", 415, "Send this with Content-Type: application/json."};
constexpr Refusal kInSetup{"setup", 403, "No update while the thermostat is set up."};
constexpr Refusal kNoLength{"length", 411, "The length of the file is missing."};

/// The beginning of a range of addresses.
struct Network {
    std::array<std::uint8_t, RequestHead::kAddressBytes> first{};
    std::size_t bits = 0;
};

/// Private, link-local and the device itself. IPv4 lies behind ten zeros and two times 0xFF.
constexpr std::array kOwnNetworks = {
    Network{.first = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 10}, .bits = 96 + 8},
    Network{.first = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 172, 16}, .bits = 96 + 12},
    Network{.first = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 192, 168}, .bits = 96 + 16},
    Network{.first = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 169, 254}, .bits = 96 + 16},
    Network{.first = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 127}, .bits = 96 + 8},
    Network{.first = {0xFE, 0x80}, .bits = 10},
    Network{.first = {0xFC}, .bits = 7},
    Network{.first = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, .bits = 128},
};

/// Ends of names that no server in the internet can have.
constexpr std::array<std::string_view, 5> kOwnEnds = {".local", ".lan", ".home", ".internal", ".home.arpa"};

[[nodiscard]] bool is_in(const Network& network, const std::array<std::uint8_t, RequestHead::kAddressBytes>& address) {
    constexpr std::size_t kByte = 8;
    constexpr unsigned kAllBits = 0xFF;
    std::size_t bits = network.bits;
    for (std::size_t i = 0; bits > 0; ++i) {
        const std::size_t here = std::min(bits, kByte);
        const unsigned mask = kAllBits << (kByte - here);
        if (((unsigned{network.first.at(i)} ^ address.at(i)) & mask & kAllBits) != 0) {
            return false;
        }
        bits -= here;
    }
    return true;
}

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

[[nodiscard]] char lower(char character) {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a') : character;
}

[[nodiscard, gnu::noinline]] bool is_same(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, {}, lower, lower);
}

[[nodiscard, gnu::noinline]] bool has_end(std::string_view name, std::string_view end) {
    return name.size() > end.size() && is_same(name.substr(name.size() - end.size()), end);
}

[[nodiscard]] bool is_number_and_dot(char character) {
    return (character >= '0' && character <= '9') || character == '.';
}

[[nodiscard, gnu::noinline]] bool has_own_end(std::string_view name) {
    return std::ranges::any_of(kOwnEnds, [name](auto end) { return has_end(name, end); });
}

/// Without ":80" and without the dot that may end a complete name.
[[nodiscard, gnu::noinline]] std::string_view name_in(std::string_view host) {
    host = host.substr(0, host.find(':'));
    return host.ends_with('.') ? host.substr(0, host.size() - 1) : host;
}

/// Somebody in the internet can point a name of their own at the thermostat. Such names always have a dot and end in
/// letters.
[[nodiscard, gnu::noinline]] bool is_own_host(std::string_view host) {
    if (host.starts_with('[')) {
        return true;  // an IPv6 address
    }
    const std::string_view name = name_in(host);
    return !name.empty() && (name.find('.') == std::string_view::npos || std::ranges::all_of(name, is_number_and_dot) ||
                             has_own_end(name));
}

[[nodiscard, gnu::noinline]] bool is_own_page(std::string_view origin, std::string_view host) {
    constexpr std::string_view kScheme = "http://";
    return origin.empty() || (origin.starts_with(kScheme) && is_same(origin.substr(kScheme.size()), host));
}

/// "application/json; charset=utf-8" is of the type "application/json".
[[nodiscard]] bool is_type(std::string_view content_type, std::string_view wanted) {
    content_type = content_type.substr(0, content_type.find(';'));
    while (content_type.ends_with(' ')) {
        content_type.remove_suffix(1);
    }
    return is_same(content_type, wanted);
}

[[nodiscard, gnu::noinline]] const Refusal* wrong_type(std::string_view content_type, RequestKind kind) {
    if (kind == RequestKind::Command) {
        return is_type(content_type, "application/json") ? nullptr : &kNoJson;
    }
    const bool may_be_missing = kind == RequestKind::ChipFile;
    return (may_be_missing && content_type.empty()) || is_type(content_type, "application/octet-stream") ? nullptr
                                                                                                         : &kNoStream;
}

}  // namespace

const Refusal* refusal_of(const RequestHead& head, RequestKind kind) {
    const auto holds_sender = [&head](const Network& network) { return is_in(network, head.sender); };
    if (std::ranges::none_of(kOwnNetworks, holds_sender) || !is_own_host(head.host) ||
        !is_own_page(head.origin, head.host)) {
        return &kForeign;
    }
    if (const Refusal* const refusal = wrong_type(head.content_type, kind); refusal != nullptr) {
        return refusal;
    }
    if (head.is_in_setup) {
        return &kInSetup;
    }
    return kind != RequestKind::Command && !head.length.has_value() ? &kNoLength : nullptr;
}

}  // namespace ot3::update
