#pragma once

#include <array>
#include <bit>
#include <bitset>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>

#include "mqtt_bench.h"
#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_session.h"

/// Two versions of the message part, for the comparison of the original with a version with fixes.
namespace ot3::test {

/// Where two versions can differ.
enum class Kind : std::uint8_t { Settings, Orders, Subscriptions, Discovery, State, Schedule, Availability, Log };
inline constexpr std::size_t kKinds = 8;

/// The fixes in the order of MqttDeviations; D65: decision 65, Link: 3d-16, Weather: 3d-17. B81 and F04 come last,
/// because they have their switches in Deviations.
enum class Fix : std::uint8_t {
    B49,
    B50,
    B51,
    B53,
    B54,
    B55,
    B56,
    B57,
    B59,
    B60,
    B61,
    B141,
    B172,
    F09,
    D65,
    B183,
    Link,
    Weather,
    B81,
    F04
};
inline constexpr std::size_t kFixes = 20;
using Fixes = std::bitset<kFixes>;

inline mqtt::MqttDeviations mqtt_fixes(const Fixes& fixes) {
    std::array<bool, sizeof(mqtt::MqttDeviations)> switches{};
    static_assert(switches.size() == kFixes - 2);
    for (std::size_t i = 0; i < switches.size(); ++i) {
        switches.at(i) = fixes.test(i);
    }
    return std::bit_cast<mqtt::MqttDeviations>(switches);
}

inline Kind kind_of(const std::string& topic) {
    return topic.ends_with("/config")     ? Kind::Discovery
           : topic.ends_with("/schedule") ? Kind::Schedule
           : topic.ends_with("/avail")    ? Kind::Availability
           : topic.ends_with("/otlog")    ? Kind::Log
                                          : Kind::State;
}

/// Stands before the text of a retained availability in Version::kept.
inline constexpr std::string_view kRetainedMark = "retained ";

/// What a version did in one pass, by kind.
using Deeds = std::array<std::string, kKinds>;

/// Settings, session and broker of one version.
class Version {
public:
    explicit Version(const Fixes& fixes)
        : fixes_(mqtt_fixes(fixes)),
          session_(kDevice, kOrigin, fixes_,
                   {.builtin_always_read = fixes.test(static_cast<std::size_t>(Fix::F04)),
                    .full_log_words = fixes.test(static_cast<std::size_t>(Fix::B81))}) {}

    [[nodiscard]] settings::Settings& settings() { return *settings_; }

    void connect() {
        waits_ = false;
        static_cast<void>(session_.last_will(*settings_, buffer_));
        session_.connected(*settings_, broker_);
    }
    void disconnect() {
        waits_ = false;
        session_.disconnected();
    }
    void accept(bool accepts) { broker_.accepts = accepts; }
    void command(std::string_view name, std::string_view payload, const link::BoilerModel& boiler,
                 bool retained = false) {
        const mqtt::Topic topic = mqtt::Topics(kDevice, settings_->get<settings::Id::MqttIdTopics>()).command(name);
        const mqtt::Order order = mqtt::take_message(*settings_, kRecipient, {topic.view(), payload, retained}, boiler,
                                                     {.mqtt = fixes_, .settings = kSettingsOriginal, .schedule = {}});
        carry_out(order, *settings_);
        // The room setpoint is compared with the other settings.
        const float value = order.kind == mqtt::Order::Kind::RoomSetpoint ? 0.0F : order.temperature_c;
        orders_ += std::to_string(static_cast<int>(order.kind)) + " " + std::to_string(value) + "\n";
    }

    Deeds pass(std::uint32_t now_ms, const mqtt::LiveValues& live, std::span<const link::TrafficEntry> log) {
        if (waits_ && reconnection_.is_due(now_ms)) {
            connect();
        }
        session_.pass(now_ms, *settings_, live, log, outbox_);
        Deeds deeds;
        if (session_.must_reconnect(*settings_)) {
            add(deeds, Kind::Subscriptions, "connection broken");
            disconnect();
            reconnection_.failed(now_ms);  // 10 s
            waits_ = true;
        }
        if (seen_revision_ != settings_->revision()) {
            seen_revision_ = settings_->revision();
            settings_text_ = text_of_settings();
        }
        add(deeds, Kind::Settings, settings_text_);
        add(deeds, Kind::Orders, orders_);
        orders_.clear();
        for (const std::string& topic : broker_.subscribed) {
            add(deeds, Kind::Subscriptions, topic);
        }
        for (const RecordingBroker::Sent& message : broker_.sent) {
            keep(message);
            add(deeds, kind_of(message.topic),
                message.topic + (message.retained ? " retained " : " ") + message.payload);
        }
        broker_.subscribed.clear();
        broker_.sent.clear();
        return deeds;
    }

    /// The last message that the broker took, by topic.
    [[nodiscard]] const std::map<std::string, std::string>& kept() const { return kept_; }
    [[nodiscard]] std::string kept_on(const std::string& topic) const {
        const auto place = kept_.find(topic);
        return place == kept_.end() ? "" : place->second;
    }
    /// Whether the library did not take the last message of this topic.
    [[nodiscard]] bool is_refused(const std::string& topic) const { return refused_.contains(topic); }

private:
    [[nodiscard]] std::string text_of_settings() const {
        std::string result;
        for (std::size_t i = 0; i < settings::kCount; ++i) {
            const json::Value value = value_of(*settings_, static_cast<settings::Id>(i));
            const bool is_text = value.type() == json::Value::Type::String;
            result += (is_text ? value.text() : std::to_string(value.number())) + "\n";
        }
        return result;
    }
    static void add(Deeds& deeds, Kind kind, const std::string& text) {
        deeds.at(static_cast<std::size_t>(kind)) += text + "\n";
    }
    /// The last message counts, also for somebody who listens and holds nothing.
    void keep(const RecordingBroker::Sent& message) {
        if (!broker_.accepts) {
            refused_.insert(message.topic);
            return;
        }
        refused_.erase(message.topic);
        const bool is_marked = message.retained && kind_of(message.topic) == Kind::Availability;
        kept_[message.topic] = (is_marked ? std::string(kRetainedMark) : "") + message.payload;
    }

    mqtt::MqttDeviations fixes_;
    std::unique_ptr<settings::Settings> settings_ = std::make_unique<settings::Settings>();
    std::string settings_text_;
    std::string orders_;
    std::optional<std::uint32_t> seen_revision_;
    RecordingBroker broker_;
    MessageBuffer buffer_{};
    mqtt::Outbox outbox_{broker_, buffer_};
    mqtt::Session session_;
    mqtt::Reconnection reconnection_;
    bool waits_ = false;  ///< after a break of our own
    std::map<std::string, std::string> kept_;
    std::set<std::string> refused_;
};

}  // namespace ot3::test
