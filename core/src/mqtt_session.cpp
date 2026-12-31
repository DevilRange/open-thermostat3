#include "ot3/mqtt_session.h"

#include <numeric>

#include "ot3/elapsed.h"
#include "ot3/mqtt_log.h"
#include "ot3/mqtt_state.h"

namespace ot3::mqtt {

namespace {

using settings::Id;

constexpr std::uint32_t kMillisecondsPerSecond = 1000;

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

[[gnu::noinline]] Outbox::Result withdraw(std::size_t index, Outbox& outbox) {
    return outbox.send(withdrawal_topic(index), std::string_view(), true);
}

[[gnu::noinline]] Outbox::Result send_announcement(const Announcer& announcer, std::size_t index, Outbox& outbox) {
    return outbox.send(announcer.topic(index), announcer.message(index, outbox.buffer()), true);
}

/// A number that stands for the text (FNV-1a), to see whether it has changed.
[[gnu::noinline]] std::uint32_t checksum(const std::optional<std::string_view>& text) {
    constexpr std::uint32_t kStart = 2'166'136'261;
    constexpr std::uint32_t kFactor = 16'777'619;
    const std::string_view characters = text.value_or("");
    return std::accumulate(characters.begin(), characters.end(), kStart, [](std::uint32_t sum, char character) {
        return (sum ^ static_cast<unsigned char>(character)) * kFactor;
    });
}

/// True if both write the same text. One buffer is enough for them.
[[gnu::noinline]] bool is_same(const Announcer& before, const Announcer& after, std::size_t index,
                               std::span<char> buffer) {
    const std::uint32_t sum = checksum(before.message(index, buffer));
    return checksum(after.message(index, buffer)) == sum;
}

[[gnu::noinline]] void subscribe_to_commands(const Topics& topics, Broker& broker) {
    broker.subscribe(topics.all_commands().view());
}

[[gnu::noinline]] void subscribe_to_integral(const Topics& topics, Broker& broker) {
    broker.subscribe(topics.integral().view());
}

/// Time between two state messages.
std::uint32_t period_ms(const settings::Settings& settings) {
    return settings.get<Id::HaStatePeriod>() * kMillisecondsPerSecond;
}

}  // namespace

Outbox::Result Outbox::send(const Topic& topic, const std::optional<std::string_view>& payload, bool retained) {
    if (!payload.has_value()) {
        ++too_long_;
        broker_->report_too_long(topic.view());
        return Result::TooLong;
    }
    if (!broker_->publish({.topic = topic.view(), .payload = *payload, .retained = retained})) {
        ++refused_;
        return Result::Refused;
    }
    return Result::Sent;
}

Topics Session::topics(const settings::Settings& settings) const {
    return {id_, settings.get<Id::MqttIdTopics>()};
}

std::optional<LastWill> Session::last_will(const settings::Settings& settings, std::span<char> buffer) {
    will_with_id_.reset();
    if (!fixes_.absence_told) {
        return std::nullopt;
    }
    const std::optional<std::string_view> all_offline = write_availability(Availability(), fixes_, buffer);
    if (!all_offline.has_value()) {
        return std::nullopt;
    }
    const Topics names = topics(settings);
    will_with_id_ = names.have_id();
    return LastWill{.topic = names.availability(), .payload = *all_offline};
}

void Session::connected(const settings::Settings& settings, Broker& broker) {
    const Topics names = topics(settings);
    subscribe_to_commands(names, broker);
    subscribe_to_integral(names, broker);
    connected_ = true;
    connected_with_id_ = settings.get<Id::MqttIdTopics>();
    all_announced_ = false;
    burner_withdrawn_ms_.reset();
    if (fixes_.absence_told) {
        sent_availability_.reset();  // the last will may stand in its place
    }
}

void Session::say_goodbye(Outbox& outbox) const {
    if (connected_ && fixes_.absence_told) {
        outbox.send(Topics(id_, connected_with_id_).availability(),
                    write_availability(Availability(), fixes_, outbox.buffer()), true);
    }
}

bool Session::must_reconnect(const settings::Settings& settings) const {
    const bool with_id = settings.get<Id::MqttIdTopics>();
    return connected_ && (connected_with_id_ != with_id || will_with_id_.value_or(with_id) != with_id);
}

bool Session::pass(std::uint32_t now_ms, const settings::Settings& settings, const LiveValues& live,
                   std::span<const link::TrafficEntry> log, Outbox& outbox) {
    if (!connected_) {
        return false;
    }
    const bool settings_changed = seen_revision_ != settings.revision();
    seen_revision_ = settings.revision();
    AnnouncedFacts facts = facts_to_announce(settings, live, fixes_);
    facts.builtin_with_any_source = builtin_with_any_source_;
    plan_announcements(settings_changed, facts, outbox.buffer());
    announce(outbox);
    follow_burner_withdrawal(now_ms);
    const bool hold_changed = fixes_.boost_from_mqtt && live.hold != sent_hold_;
    const bool state_is_due = settings_changed || hold_changed || has_elapsed(now_ms, state_ms_, period_ms(settings));
    const bool state_is_sent = state_is_due && send_state(now_ms, settings_changed, settings, live, outbox);
    if (schedule_is_due(settings)) {
        send_schedule(settings, outbox);
    }
    const Availability online = availability_of(settings, live, fixes_);
    if (settings_changed || online != sent_availability_ ||
        has_elapsed(now_ms, availability_ms_, 2 * period_ms(settings))) {
        send_availability(now_ms, settings, online, outbox);
    }
    if (fixes_.absence_told && must_reconnect(settings)) {
        clear_old_availability(settings, outbox);
    }
    return state_is_sent && send_log(settings, log, outbox);
}

void Session::plan_announcements(bool settings_changed, const AnnouncedFacts& facts, std::span<char> buffer) {
    if (must_announce_all(settings_changed, facts)) {
        plan_all(facts);
        all_announced_ = true;
    } else if (fixes_.only_news_announced) {
        plan_changed(facts, buffer);
    }
    announced_ = facts;
}

bool Session::must_announce_all(bool settings_changed, const AnnouncedFacts& facts) const {
    if (fixes_.only_news_announced) {
        return !all_announced_;
    }
    return settings_changed || (fixes_.limits_announced && facts.manual != announced_.manual);
}

/// Our own entities only if they are offered, or were until now: an empty message then removes them.
void Session::plan_all(const AnnouncedFacts& facts) {
    const Announcer before(id_, origin_, announced_);
    const Announcer now(id_, origin_, facts);
    waiting_.set();
    for (std::size_t i = kAnnouncements; i < kAnnouncements + kOwnAnnouncements; ++i) {
        waiting_.set(kWithdrawals + i, before.is_offered(i) || now.is_offered(i) || now.may_be_left(i));
    }
}

/// Compares the texts, but only if there is a reason: it takes time to write all of them twice.
void Session::plan_changed(const AnnouncedFacts& facts, std::span<char> buffer) {
    if (facts == announced_) {
        return;
    }
    const Announcer before(id_, origin_, announced_);
    const Announcer after(id_, origin_, facts);
    for (std::size_t i = 0; i < kAnnouncements + kOwnAnnouncements; ++i) {
        if (!is_same(before, after, i, buffer)) {
            waiting_.set(kWithdrawals + i);
        }
    }
}

/// With B54 a message that the library did not take is sent again in the next pass, because nothing else repeats it.
void Session::announce(Outbox& outbox) {
    if (waiting_.none()) {
        return;
    }
    const Announcer announcer(id_, origin_, announced_);
    for (std::size_t i = 0; i < waiting_.size(); ++i) {
        if (!waiting_.test(i)) {
            continue;
        }
        // Withdrawals come first, then the announcements.
        const Outbox::Result result =
            i < kWithdrawals ? withdraw(i, outbox) : send_announcement(announcer, i - kWithdrawals, outbox);
        if (result == Outbox::Result::Refused && fixes_.only_news_announced) {
            return;
        }
        waiting_.reset(i);
    }
}

void Session::follow_burner_withdrawal(std::uint32_t now_ms) {
    constexpr std::size_t kFirst = kWithdrawals + kAnnouncements + kOwnAnnouncements - kBurnerAnnouncements;
    const bool is_waiting = (waiting_ >> kFirst).any();
    if (is_waiting || announced_.burner_protection || !announced_.burner_was_announced) {
        burner_withdrawn_ms_.reset();
    } else if (!burner_withdrawn_ms_.has_value()) {
        burner_withdrawn_ms_ = now_ms;
    }
}

/// A message can get lost with the connection, and nobody is told. The library ends a connection on which the broker
/// does not answer its pings, so one that has lasted for three times that long has brought everything before.
bool Session::burner_is_withdrawn(std::uint32_t now_ms) const {
    constexpr std::uint32_t kSurelyArrivedMs = 3 * kKeepAliveS * kMillisecondsPerSecond;
    return connected_ && burner_withdrawn_ms_.has_value() &&
           has_elapsed(now_ms, *burner_withdrawn_ms_, kSurelyArrivedMs);
}

/// The same text again is left out for a while. As it contains the uptime, this only matters with the period 0, which
/// can be restored but not chosen.
bool Session::send_state(std::uint32_t now_ms, bool settings_changed, const settings::Settings& settings,
                         const LiveValues& live, Outbox& outbox) {
    constexpr std::uint32_t kRepeatedAfterMs = 30'000;
    const std::optional<std::string_view> text =
        write_state(id_, settings, live, !state_sent_, fixes_, outbox.buffer());
    const std::uint32_t sum = checksum(text);
    if (!settings_changed && sum == state_sum_ && !has_elapsed(now_ms, state_ms_, kRepeatedAfterMs)) {
        return false;
    }
    state_sum_ = sum;
    const Outbox::Result result = outbox.send(topics(settings).state(), text, false);
    if (result == Outbox::Result::Sent) {
        state_sent_ = true;
        sent_hold_ = live.hold;
    }
    state_ms_ = now_ms;
    return true;
}

bool Session::schedule_is_due(const settings::Settings& settings) const {
    const bool text_changed = fixes_.changed_schedule_sent && settings.changed_since(Id::Schedule, schedule_revision_);
    return text_changed || sent_schedule_enabled_ != settings.get<Id::ScheduleEn>();
}

void Session::send_schedule(const settings::Settings& settings, Outbox& outbox) {
    const std::optional<std::string_view> text = write_schedule(settings, outbox.buffer());
    const Outbox::Result result = outbox.send(topics(settings).schedule(), text, false);
    if (result == Outbox::Result::Refused && fixes_.changed_schedule_sent) {
        return;  // again in the next pass
    }
    sent_schedule_enabled_ = settings.get<Id::ScheduleEn>();
    schedule_revision_ = settings.revision();
}

/// With B50 it has to replace the last will at the broker, so it is sent again if the library did not take it.
void Session::send_availability(std::uint32_t now_ms, const settings::Settings& settings, const Availability& online,
                                Outbox& outbox) {
    const std::optional<std::string_view> text = write_availability(online, fixes_, outbox.buffer());
    const Outbox::Result result = outbox.send(topics(settings).availability(), text, fixes_.absence_told);
    availability_ms_ = now_ms;
    sent_availability_ = online;
    if (result == Outbox::Result::Refused && fixes_.absence_told) {
        sent_availability_.reset();
    }
}

/// With B50 the availability is retained. On topics that are given up it would be "online" for ever.
void Session::clear_old_availability(const settings::Settings& settings, Outbox& outbox) const {
    outbox.send(Topics(id_, !settings.get<Id::MqttIdTopics>()).availability(), std::string_view(), true);
}

/// While the log is off nothing is taken, so that the words before it was switched on are sent first.
bool Session::send_log(const settings::Settings& settings, std::span<const link::TrafficEntry> log,
                       Outbox& outbox) const {
    const LogFormat format = log_format(settings.get<Id::OtMqttOut>());
    if (format == LogFormat::None) {
        return false;
    }
    const std::optional<std::string_view> text = write_log(format, log, full_log_words_, outbox.buffer());
    if (!text.has_value() || !text->empty()) {
        outbox.send(topics(settings).opentherm_log(), text, false);
    }
    return true;
}

bool Session::send_integral(std::string_view text, Outbox& outbox) const {
    return outbox.send(Topics(id_, true).integral(), text, true) == Outbox::Result::Sent;
}

}  // namespace ot3::mqtt
