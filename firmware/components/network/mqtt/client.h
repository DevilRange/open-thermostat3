#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "connection.h"
#include "mqtt_part.h"
#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_log.h"
#include "ot3/mqtt_session.h"
#include "ot3/network/unit.h"
#include "ot3/settings.h"

namespace ot3::network {

/// The large part of what the client needs; it may lie in slow memory.
struct ClientMemory {
    settings::Settings settings;  ///< a copy, renewed when they have changed
    std::array<char, mqtt::kMessageBuffer> message{};
    std::array<link::TrafficEntry, mqtt::kMostLogEntries> log{};
};

/// Connects to the broker and sends what is due (spec 03d, 4.1 and 4.2). Belongs to the task `ha-mqtt`.
///
/// Each pass has one job in the main loop, which copies settings and values. Everything that may wait for the network
/// comes after it, so that the heating never waits for a broker.
class MqttClient {
public:
    struct Identity {
        mqtt::DeviceId id;
        mqtt::Origin origin;
    };
    /// Everything has to outlive the client.
    MqttClient(Unit& unit, Connection& connection, const Identity& identity, ClientMemory& memory);

    /// Every mqtt::kPassMs, with or without a network.
    void pass(std::uint32_t now_ms, const NetworkState& network);

    /// For every task.
    [[nodiscard]] MqttStatus status() const;

private:
    void look(const NetworkState& network);
    void copy_settings(const settings::Settings& present);
    void copy_values(MainLoop& main);
    void say_goodbye();
    void leave();
    void follow_connection(std::uint32_t now_ms);
    void check_hearing(std::uint32_t now_ms);
    [[nodiscard]] bool begin();
    void connect_if_due(std::uint32_t now_ms);
    void try_again_later(std::uint32_t now_ms);
    void send(std::uint32_t now_ms);

    Unit* unit_;
    Connection* connection_;
    mqtt::DeviceId id_;
    ClientMemory* memory_;
    mqtt::Session session_;
    mqtt::Reconnection reconnection_;

    std::optional<std::uint32_t> copied_revision_;  // of the application's settings; nothing: there is no copy yet
    bool access_has_changed_ = false;               // address or login, since the last pass
    bool had_network_ = false;                      // since the start
    LinkReport::Step seen_step_ = LinkReport::Step::None;
    std::uint32_t step_since_ms_ = 0;              // only for Trying and Up
    bool is_heard_ = false;                        // hearing() needs no more attention on this connection
    std::optional<std::uint32_t> begun_revision_;  // of the settings that the library's client was made with

    static constexpr std::size_t kLongestIntegral = 32;

    bool has_values_ = false;  // the next ones are of this pass
    mqtt::LiveValues live_;
    std::size_t log_count_ = 0;
    std::size_t log_sent_ = 0;              // so many words can be forgotten
    bool are_burner_sensors_gone_ = false;  // the main loop has yet to be told
    std::array<char, kLongestIntegral> integral_{};
    std::size_t integral_length_ = 0;  // stays until the library has taken it: the main loop gives it only once

    std::atomic<bool> is_in_use_ = false;
    std::atomic<bool> is_login_unusable_ = false;
};

}  // namespace ot3::network
