#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/settings.h"

/// The connection to the user's own broker (spec 03d, 4.1): where to, when, and what the device build has to provide.
namespace ot3::mqtt {

struct Message {
    std::string_view topic;
    std::string_view payload;
    bool retained = false;
};

/// Size of the buffer in which the messages are built one after the other: enough for the longest state, 50 entries of
/// the log and every schedule that can be stored (Storage::kLongestText).
inline constexpr std::size_t kMessageBuffer = 4096;

/// The MQTT library, seen from here. Everything is sent and subscribed with QoS 0. The views are only valid during the
/// call.
class Broker {
public:
    Broker() = default;
    Broker(const Broker&) = delete;
    Broker& operator=(const Broker&) = delete;
    Broker(Broker&&) = delete;
    Broker& operator=(Broker&&) = delete;

    /// False if the library did not take the message.
    [[nodiscard]] virtual bool publish(const Message& message) = 0;
    virtual void subscribe(std::string_view filter) = 0;
    /// This message did not fit in the buffer and is not sent. For one line in the log.
    virtual void report_too_long(std::string_view topic) = 0;

protected:
    ~Broker() = default;
};

inline constexpr std::uint32_t kKeepAliveS = 20;
inline constexpr std::uint32_t kNetworkTimeoutMs = 10'000;

/// User and password without blanks at both ends; empty = none.
struct Login {
    std::string_view user;
    std::string_view password;
};
[[nodiscard]] Login login_of(const settings::Settings& settings);

/// No broker is set: there is no connection.
[[nodiscard]] bool is_off(const settings::Settings& settings);
/// `mqtt://` or `mqtts://` with name and port. Nothing if the buffer is too small.
[[nodiscard]] std::optional<std::string_view> write_address(const settings::Settings& settings, std::span<char> buffer);

/// Why there is no connection.
enum class ConnectionFault : std::uint8_t {
    Unknown,    ///< only that it is gone
    Transport,  ///< network, address or TLS
    Refused,    ///< the broker answered, but not with yes
    Other,
};
/// For the status line of the screen and the web page, which put "MQTT error: " in front. `refusal`: return code of the
/// broker (CONNACK), only for Refused. To be forgotten with the next connection.
[[nodiscard]] std::string_view fault_text(ConnectionFault fault, std::uint8_t refusal);

/// Tells when to connect.
class Reconnection {
public:
    /// When the network is there for the first time after the start, and when address, port, TLS, user or password
    /// changed (settings::Notice::mqtt_access): a moment later, with TLS after 4 s.
    void begin(std::uint32_t now_ms, bool uses_tls);
    void connected() { refusals_ = 0; }
    /// The connection broke or did not come about.
    void failed(std::uint32_t now_ms);
    /// The broker did not accept the login. The pause grows with each refusal in a row.
    void refused(std::uint32_t now_ms);

    /// To be asked while there is no connection.
    [[nodiscard]] bool is_due(std::uint32_t now_ms);

private:
    std::optional<std::uint32_t> pause_since_ms_;
    std::uint32_t pause_ms_ = 0;
    unsigned refusals_ = 0;
};

}  // namespace ot3::mqtt
