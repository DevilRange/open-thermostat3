#pragma once

#include <cstdint>
#include <string_view>

#include "ot3/mqtt_broker.h"

namespace ot3::network {

/// How the connection stands. Small enough to be handed from task to task in one piece.
struct LinkReport {
    enum class Step : std::uint8_t {
        None,  ///< nothing was begun
        Trying,
        Up,    ///< the broker has accepted the login
        Down,  ///< it broke, or did not come about
    };
    Step step = Step::None;
    bool has_failed = false;  ///< since it was up last; then the next two say why
    mqtt::ConnectionFault fault = mqtt::ConnectionFault::Unknown;
    std::uint8_t refusal = 0;  ///< the broker's answer, for ConnectionFault::Refused
};

/// What came of the subscriptions of this connection. Without them no command arrives, and nobody would notice.
enum class Hearing : std::uint8_t {
    Waiting,  ///< the broker has yet to answer
    Yes,
    Refused,  ///< the broker does not allow one of them
    Failed,   ///< one could not be asked for
};

/// Everything for the login. The texts end with a zero byte and are only valid during the call.
struct Access {
    const char* address = nullptr;
    const char* client_id = nullptr;
    const char* user = nullptr;      ///< empty: none
    const char* password = nullptr;  ///< empty: none
    std::uint32_t timeout_ms = mqtt::kNetworkTimeoutMs;
    /// Topic and text of the last will, which the broker keeps. No topic: there is none.
    const char* will_topic = nullptr;
    std::string_view will;
};

/// The MQTT library as the client uses it: it connects when it is told to and never by itself. For one task, except
/// report().
class Connection : public mqtt::Broker {
public:
    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) = delete;
    Connection& operator=(Connection&&) = delete;

    /// Makes a new client in the library and starts to connect. end() has to be called before. False: no memory, or
    /// the address is none.
    [[nodiscard]] virtual bool begin(const Access& access) = 0;
    /// Connects once more with the same login. Only when the connection is down.
    virtual void again() = 0;
    /// Takes leave of the broker, if it is connected, and gives back all memory. May wait as long as `timeout_ms`.
    /// Allowed at any time.
    virtual void end() = 0;
    /// For every task.
    [[nodiscard]] virtual LinkReport report() const = 0;
    /// Only while the connection is up.
    [[nodiscard]] virtual Hearing hearing() const = 0;

protected:
    ~Connection() = default;
};

}  // namespace ot3::network
