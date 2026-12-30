#include "client.h"

#include <algorithm>
#include <array>
#include <span>

#include "note.h"
#include "ot3/elapsed.h"
#include "ot3/settings_effects.h"
#include "ot3/settings_table.h"

namespace ot3::network {

namespace {

using settings::Id;
using Step = LinkReport::Step;

constexpr std::array kAccessSettings = {Id::MqttIp, Id::MqttPort, Id::MqttUseTls, Id::MqttUser, Id::MqttPass};

/// Longer than any attempt: name, connection, TLS and login take at most a minute each. Without memory the library ends
/// its task and says nothing.
constexpr std::uint32_t kLongestAttemptMs = 300'000;
/// The library repeats a subscription for 30 s and then forgets it, without a word.
constexpr std::uint32_t kLongestAnswerMs = 35'000;
/// Of brokers without TLS; those with TLS mostly listen on 8883.
constexpr std::int32_t kPortWithoutTls = 1883;

/// Puts texts one after the other into a buffer, each with a zero byte behind it, as the library wants them.
class Texts {
public:
    explicit Texts(std::span<char> memory) : rest_(memory) {}

    /// Memory for a text that is written there and then taken with keep().
    [[nodiscard]] std::span<char> rest() const { return rest_; }
    /// The first characters of rest(). Nothing if there is no room for the zero byte, or if the text has one itself
    /// and would be cut.
    [[nodiscard]] const char* keep(std::size_t length) {
        const std::string_view text(rest_.data(), std::min(length, rest_.size()));
        if (length >= rest_.size() || text.find('\0') != std::string_view::npos) {
            return nullptr;
        }
        rest_[length] = '\0';
        rest_ = rest_.subspan(length + 1);
        return text.data();
    }
    [[nodiscard]] const char* add(std::string_view text) { return keep(text.copy(rest_.data(), rest_.size())); }

private:
    std::span<char> rest_;
};

}  // namespace

MqttClient::MqttClient(Unit& unit, Connection& connection, const Identity& identity, ClientMemory& memory)
    : unit_(&unit),
      connection_(&connection),
      id_(identity.id),
      memory_(&memory),
      session_(identity.id, identity.origin, mqtt::MqttDeviations(), Deviations()) {}

/// Takes over what has changed. If a text does not fit, because another one has yet to become shorter, the next pass
/// tries again.
void MqttClient::copy_settings(const settings::Settings& present) {
    if (copied_revision_ == present.revision()) {
        return;
    }
    settings::Settings& copy = memory_->settings;
    const bool is_first = !copied_revision_.has_value();
    const std::uint32_t before = copy.revision();
    bool is_complete = true;
    for (const settings::Row& row : settings::kTable) {
        if (is_first || present.changed_since(row.id, *copied_revision_)) {
            is_complete = copy.set(row.id, present.value(row.id)) && is_complete;
        }
    }
    if (is_complete) {
        copied_revision_ = present.revision();
    }
    if (std::ranges::any_of(kAccessSettings, [&](Id id) { return copy.changed_since(id, before); })) {
        access_has_changed_ = true;
    }
}

void MqttClient::copy_values(MainLoop& main) {
    if (log_sent_ != 0) {
        main.drop_traffic_log(log_sent_);
        log_sent_ = 0;
    }
    const std::span<const link::TrafficEntry> log = main.traffic_log();
    log_count_ = std::min(log.size(), memory_->log.size());
    std::ranges::copy(log.first(log_count_), memory_->log.begin());
    std::array<char, kLongestIntegral> integral{};
    if (const std::string_view text = main.integral_to_send(integral); !text.empty()) {
        integral_length_ = text.copy(integral_.data(), integral_.size());
    }
    if (are_burner_sensors_gone_) {
        main.burner_sensors_are_gone();
        are_burner_sensors_gone_ = false;
    }
    main.read(live_);
}

/// The job of a pass. If the main loop has no time for it, the settings stay as they were and nothing is sent.
void MqttClient::look(const NetworkState& network) {
    const bool is_up = seen_step_ == Step::Up;
    const bool is_done = unit_->in_main_loop([&](MainLoop& main) {
        copy_settings(main.settings());
        if (is_up) {
            copy_values(main);
        }
    });
    has_values_ = is_done && is_up;
    if (network.signal_dbm.has_value()) {
        live_.wifi_rssi_dbm = *network.signal_dbm;
    }
}

/// Before leave(), if the connection is up and its topics stay as they are.
void MqttClient::say_goodbye() {
    if (seen_step_ == Step::Up) {
        mqtt::Outbox outbox(*connection_, memory_->message);
        session_.say_goodbye(outbox);
    }
}

/// Ends the connection, so that the next one is made with the present settings.
void MqttClient::leave() {
    if (begun_revision_.has_value()) {
        connection_->end();
        begun_revision_.reset();
    }
    session_.disconnected();
    seen_step_ = Step::None;
}

void MqttClient::follow_connection(std::uint32_t now_ms) {
    const LinkReport link = connection_->report();
    if (link.step == seen_step_) {
        return;
    }
    seen_step_ = link.step;
    step_since_ms_ = now_ms;
    if (link.step == Step::Up) {
        is_heard_ = false;
        reconnection_.connected();
        session_.connected(memory_->settings, *connection_);
    } else if (link.step == Step::Down) {
        session_.disconnected();
        if (link.fault == mqtt::ConnectionFault::Refused) {
            reconnection_.refused(now_ms);
        } else {
            reconnection_.failed(now_ms);
        }
    }
}

/// A connection on which no command can arrive is made anew. If the broker does not allow the subscriptions, it stays:
/// the values still go out, and a new one would be no better.
void MqttClient::check_hearing(std::uint32_t now_ms) {
    if (seen_step_ != Step::Up || is_heard_) {
        return;
    }
    const Hearing hearing = connection_->hearing();
    if (hearing == Hearing::Refused) {
        note_mqtt("the broker does not allow to subscribe; no command can arrive");
    }
    is_heard_ = hearing == Hearing::Refused || hearing == Hearing::Yes;
    const bool takes_too_long = has_elapsed(now_ms, step_since_ms_, kLongestAnswerMs);
    if (hearing == Hearing::Failed || (hearing == Hearing::Waiting && takes_too_long)) {
        note_mqtt("no subscription, connecting again");
        say_goodbye();
        try_again_later(now_ms);
    }
}

void MqttClient::try_again_later(std::uint32_t now_ms) {
    leave();
    reconnection_.failed(now_ms);
}

/// Makes a new client in the library, with the present settings.
bool MqttClient::begin() {
    const settings::Settings& settings = memory_->settings;
    Texts texts(memory_->message);
    const std::optional<std::string_view> address = mqtt::write_address(settings, texts.rest());
    const char* const kept_address = address.has_value() ? texts.keep(address->size()) : nullptr;
    const mqtt::Login login = mqtt::login_of(settings);
    Access access{
        .address = kept_address,
        .client_id = texts.add(id_.client_id()),
        .user = texts.add(login.user),
        .password = texts.add(login.password),
        .timeout_ms = settings::mqtt_timeout_ms(settings, settings::SettingsDeviations()),
        .will_topic = nullptr,
        .will = {},
    };
    is_login_unusable_ = access.address == nullptr || access.user == nullptr || access.password == nullptr;
    if (is_login_unusable_) {
        note_mqtt("address, user or password cannot be used");
        return false;
    }
    if (settings.get<Id::MqttUseTls>() && settings.get<Id::MqttPort>() == kPortWithoutTls) {
        note_mqtt("TLS is on, but 1883 is the usual port without TLS");
    }
    if (const std::optional<mqtt::LastWill> will = session_.last_will(settings, texts.rest()); will.has_value()) {
        access.will = will->payload;
        static_cast<void>(texts.keep(will->payload.size()));
        access.will_topic = texts.add(will->topic.view());
    }
    return connection_->begin(access);
}

void MqttClient::connect_if_due(std::uint32_t now_ms) {
    if (seen_step_ == Step::Trying) {
        if (has_elapsed(now_ms, step_since_ms_, kLongestAttemptMs)) {
            note_mqtt("the library does not answer, connecting again");
            try_again_later(now_ms);
        }
        return;
    }
    if (!reconnection_.is_due(now_ms)) {
        return;
    }
    step_since_ms_ = now_ms;
    if (begun_revision_ == memory_->settings.revision()) {
        connection_->again();
        seen_step_ = Step::Trying;
        return;
    }
    leave();
    if (begin()) {
        begun_revision_ = memory_->settings.revision();
        seen_step_ = Step::Trying;
    } else {
        seen_step_ = Step::Down;
        reconnection_.failed(now_ms);
    }
}

void MqttClient::send(std::uint32_t now_ms) {
    const settings::Settings& settings = memory_->settings;
    mqtt::Outbox outbox(*connection_, memory_->message);
    if (session_.pass(now_ms, settings, live_, std::span(memory_->log).first(log_count_), outbox)) {
        log_sent_ = log_count_;
    }
    are_burner_sensors_gone_ = session_.burner_is_withdrawn(now_ms);
    if (integral_length_ != 0 && session_.send_integral({integral_.data(), integral_length_}, outbox)) {
        integral_length_ = 0;
    }
    if (session_.must_reconnect(settings)) {
        try_again_later(now_ms);  // after the usual pause, as in the original
    }
}

void MqttClient::pass(std::uint32_t now_ms, const NetworkState& network) {
    look(network);
    const bool is_in_use = !mqtt::is_off(memory_->settings);
    is_in_use_ = is_in_use;
    if (access_has_changed_) {
        say_goodbye();
        leave();
        is_login_unusable_ = false;
    }
    if (access_has_changed_ || !had_network_) {
        access_has_changed_ = false;
        had_network_ = network.is_up;  // so the first pause counts from the pass that sees the network
        reconnection_.begin(now_ms, memory_->settings.get<Id::MqttUseTls>());
    }
    follow_connection(now_ms);
    check_hearing(now_ms);
    if (has_values_ && seen_step_ == Step::Up) {
        send(now_ms);
    } else if (is_in_use && network.is_up && seen_step_ != Step::Up) {
        connect_if_due(now_ms);
    }
}

MqttStatus MqttClient::status() const {
    const LinkReport link = connection_->report();
    std::string_view error;
    if (is_login_unusable_) {
        error = mqtt::fault_text(mqtt::ConnectionFault::Other, 0);
    } else if (link.has_failed) {
        error = mqtt::fault_text(link.fault, link.refusal);
    }
    return {.in_use = is_in_use_, .connected = link.step == Step::Up, .error = error};
}

}  // namespace ot3::network
