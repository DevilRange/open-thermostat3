#pragma once

#include <bitset>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/deviations.h"
#include "ot3/mqtt_availability.h"
#include "ot3/mqtt_broker.h"
#include "ot3/mqtt_deviations.h"
#include "ot3/mqtt_discovery.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_topics.h"
#include "ot3/ot_traffic.h"
#include "ot3/settings.h"

namespace ot3::mqtt {

/// How often Session::pass has to be called.
inline constexpr std::uint32_t kPassMs = 250;

/// Where messages go: they are built in `buffer` (kMessageBuffer), one after the other, and handed to the broker.
class Outbox {
public:
    Outbox(Broker& broker, std::span<char> buffer) : broker_(&broker), buffer_(buffer) {}

    [[nodiscard]] std::span<char> buffer() const { return buffer_; }

    enum class Result : std::uint8_t {
        Sent,
        Refused,  ///< the library did not take it; it may do so later
        TooLong,  ///< it did not fit in the buffer and never will
    };
    /// Sends the message, if there is one: nothing means that the buffer was too small.
    Result send(const Topic& topic, const std::optional<std::string_view>& payload, bool retained);

    [[nodiscard]] unsigned too_long() const { return too_long_; }
    [[nodiscard]] unsigned refused() const { return refused_; }

private:
    Broker* broker_;
    std::span<char> buffer_;
    unsigned too_long_ = 0;
    unsigned refused_ = 0;
};

/// What the broker sends for us, retained, when the connection breaks without a farewell.
struct LastWill {
    Topic topic;
    std::string_view payload;  ///< in the buffer that was given
};

/// Decides what is sent to the broker and when (spec 03d, 4.2 and 5). It belongs to the MQTT task.
class Session {
public:
    /// The texts of `origin` have to outlive the session.
    Session(const DeviceId& id, const Origin& origin, const MqttDeviations& fixes, const Deviations& link_fixes)
        : id_(id),
          origin_(origin),
          fixes_(fixes),
          full_log_words_(link_fixes.full_log_words),
          builtin_with_any_source_(link_fixes.builtin_always_read) {}

    /// To be given to the library before each connection. Nothing in the original (B50).
    [[nodiscard]] std::optional<LastWill> last_will(const settings::Settings& settings, std::span<char> buffer);
    /// The broker has accepted the login. Subscribes; the messages come with the next pass.
    void connected(const settings::Settings& settings, Broker& broker);
    void disconnected() { connected_ = false; }
    /// Before a connection is ended with a farewell: the broker then forgets the last will, and the retained "online"
    /// would stay for ever. So this sends the text of the last will. Not if must_reconnect: that topic is empty
    /// already.
    void say_goodbye(Outbox& outbox) const;
    /// `mqttIdTopics` has changed since the connection: break it, once. The library connects again after its usual
    /// pause and connected() subscribes to the new topics. To be asked after each pass, so that mostly the
    /// announcements go out first; otherwise they come after the new connection.
    [[nodiscard]] bool must_reconnect(const settings::Settings& settings) const;

    /// Sends what is due. `log`: the OpenTherm words since the log was sent last (collects_log). True if the log was
    /// taken; the caller then starts a new one.
    bool pass(std::uint32_t now_ms, const settings::Settings& settings, const LiveValues& live,
              std::span<const link::TrafficEntry> log, Outbox& outbox);

    /// The two sensors of burner protection (F05) have been removed, and the broker surely has got that:
    /// LiveValues::burner_was_announced can be forgotten.
    [[nodiscard]] bool burner_is_withdrawn(std::uint32_t now_ms) const;

    /// The retained copy of the integral, when control::IntegralStore asks for it. False if the library did not take
    /// it.
    [[nodiscard]] bool send_integral(std::string_view text, Outbox& outbox) const;

private:
    [[nodiscard]] Topics topics(const settings::Settings& settings) const;
    void plan_announcements(bool settings_changed, const AnnouncedFacts& facts, std::span<char> buffer);
    void plan_all(const AnnouncedFacts& facts);
    void plan_changed(const AnnouncedFacts& facts, std::span<char> buffer);
    [[nodiscard]] bool must_announce_all(bool settings_changed, const AnnouncedFacts& facts) const;
    void announce(Outbox& outbox);
    void follow_burner_withdrawal(std::uint32_t now_ms);
    [[nodiscard]] bool schedule_is_due(const settings::Settings& settings) const;
    /// False if the message is left out.
    bool send_state(std::uint32_t now_ms, bool settings_changed, const settings::Settings& settings,
                    const LiveValues& live, Outbox& outbox);
    void send_schedule(const settings::Settings& settings, Outbox& outbox);
    void send_availability(std::uint32_t now_ms, const settings::Settings& settings, const Availability& online,
                           Outbox& outbox);
    bool send_log(const settings::Settings& settings, std::span<const link::TrafficEntry> log, Outbox& outbox) const;
    void clear_old_availability(const settings::Settings& settings, Outbox& outbox) const;

    DeviceId id_;
    Origin origin_;
    MqttDeviations fixes_;
    bool full_log_words_;
    bool builtin_with_any_source_;

    bool connected_ = false;
    bool connected_with_id_ = false;    ///< `mqttIdTopics` of this connection
    std::optional<bool> will_with_id_;  ///< the same when its last will was made; nothing if it has none

    std::optional<std::uint32_t> seen_revision_;  ///< of the settings, in the last pass with a connection
    AnnouncedFacts announced_;                    ///< what the last announcements were made of
    bool all_announced_ = false;                  ///< since the connection
    std::bitset<kWithdrawals + kAnnouncements + kOwnAnnouncements> waiting_;  ///< announcements that have to be sent
    std::optional<std::uint32_t> burner_withdrawn_ms_;                        ///< since when, on this connection

    bool state_sent_ = false;            ///< since the start
    std::uint32_t state_ms_ = 0;         ///< time of the last state message
    std::uint32_t state_sum_ = 0;        ///< its checksum
    HoldReport sent_hold_{};             ///< the hold in the last one that the library took
    std::uint32_t availability_ms_ = 0;  ///< time of the last availability message
    std::optional<Availability> sent_availability_;
    std::optional<bool> sent_schedule_enabled_;
    std::uint32_t schedule_revision_ = 0;  ///< of the settings when the schedule was sent last
};

}  // namespace ot3::mqtt
