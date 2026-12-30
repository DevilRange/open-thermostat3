#include "ot3/mqtt_broker.h"

#include <algorithm>

#include "ot3/elapsed.h"
#include "ot3/mqtt_text.h"
#include "ot3/number_text.h"

namespace ot3::mqtt {

namespace {

using settings::Id;

// Spec 03d, 4.1.
constexpr std::uint32_t kPauseMs = 10'000;
constexpr std::uint32_t kFirstRefusalPauseMs = 30'000;
constexpr std::uint32_t kFirstPauseMs = 500;
constexpr std::uint32_t kFirstPauseTlsMs = 4000;
constexpr unsigned kMostRefusals = 6;

}  // namespace

Login login_of(const settings::Settings& settings) {
    return {
        .user = control::without_blanks(settings.get<Id::MqttUser>()),
        .password = control::without_blanks(settings.get<Id::MqttPass>()),
    };
}

bool is_off(const settings::Settings& settings) {
    return settings.get<Id::MqttIp>().empty();
}

std::optional<std::string_view> write_address(const settings::Settings& settings, std::span<char> buffer) {
    TextWriter out(buffer);
    out.put(settings.get<Id::MqttUseTls>() ? "mqtts://" : "mqtt://");
    out.put(settings.get<Id::MqttIp>());
    out.put(':');
    out.put_whole(settings.get<Id::MqttPort>());
    return out.text();
}

std::string_view fault_text(ConnectionFault fault, std::uint8_t refusal) {
    constexpr std::uint8_t kBadUsername = 4;
    constexpr std::uint8_t kNotAuthorized = 5;
    switch (fault) {
        case ConnectionFault::Transport:
            return "TCP/TLS transport error";
        case ConnectionFault::Refused:
            if (refusal == kBadUsername) {
                return "Bad username or password (CONNACK 4 BAD_USERNAME)";
            }
            if (refusal == kNotAuthorized) {
                return "Bad username or password (CONNACK 5 NOT_AUTHORIZED)";
            }
            return "Connection refused";
        case ConnectionFault::Other:
            return "MQTT error";
        case ConnectionFault::Unknown:
            break;
    }
    return "Disconnected";
}

void Reconnection::begin(std::uint32_t now_ms, bool uses_tls) {
    refusals_ = 0;
    pause_since_ms_ = now_ms;
    pause_ms_ = uses_tls ? kFirstPauseTlsMs : kFirstPauseMs;
}

void Reconnection::failed(std::uint32_t now_ms) {
    pause_since_ms_ = now_ms;
    pause_ms_ = kPauseMs;
}

void Reconnection::refused(std::uint32_t now_ms) {
    refusals_ = std::min(refusals_ + 1, kMostRefusals);
    pause_since_ms_ = now_ms;
    pause_ms_ = kFirstRefusalPauseMs << (refusals_ - 1);
}

bool Reconnection::is_due(std::uint32_t now_ms) {
    if (pause_since_ms_.has_value() && has_elapsed(now_ms, *pause_since_ms_, pause_ms_)) {
        pause_since_ms_.reset();  // for good, whatever the counter does
    }
    return !pause_since_ms_.has_value();
}

}  // namespace ot3::mqtt
