#include "commands.h"

#include <array>

#include "note.h"
#include "ot3/mqtt_text.h"
#include "own_settings.h"

namespace ot3::network {

namespace {

using schedule::HoldMode;
using Kind = mqtt::Order::Kind;

constexpr std::string_view kIgnoredAsKept = "ignored, because the broker had kept it: ";

/// A line for a jump as in the original, which has none for a value that is dropped because another source is chosen.
void push(MainLoop& main, control::PushedTemperature& target, float value_c, bool is_kept, std::string_view command) {
    const control::Arrival arrival = is_kept ? control::Arrival::Kept : control::Arrival::Live;
    const control::PushResult result = target.push(main.now_ms(), value_c, arrival);
    if (result == control::PushResult::Jump) {
        note_mqtt("more than 10 K from the last value; dropped, the next one counts: ", command);
    } else if (result == control::PushResult::Outdated) {
        note_mqtt(kIgnoredAsKept, command);
    }
}

/// Everything that a command can want besides changed settings.
void follow(MainLoop& main, const mqtt::Order& order, bool is_kept) {
    switch (order.kind) {
        case Kind::RoomTemperature:
            push(main, main.sensors().pushed_room(), order.temperature_c, is_kept, "temperature");
            return;
        case Kind::OutsideTemperature:
            push(main, main.sensors().pushed_outside(), order.temperature_c, is_kept, "outside_temperature");
            return;
        case Kind::RoomSetpoint:
            main.set_room_setpoint(order.temperature_c);
            return;
        case Kind::DisplayOn:
            main.ask_display(DisplayWish::On);
            return;
        case Kind::DisplayDim:
            main.ask_display(DisplayWish::Dim);
            return;
        case Kind::DisplayOff:
            main.ask_display(DisplayWish::Off);
            return;
        case Kind::None:
        case Kind::IntegralMessage:
        case Kind::Config:
        case Kind::Hold:
        case Kind::EndBoost:
        case Kind::KeptCommand:
            return;
    }
}

/// `config` can want several things at once.
void follow_config(MainLoop& main, const mqtt::Order& order) {
    if (order.config.integral.has_value() && !main.set_integral(*order.config.integral)) {
        note_mqtt("config: pidIntegral cannot be set now");
    }
    if (order.log_stream.value_or(false)) {
        note_mqtt("config: otLogStream does nothing here, it sent the OpenTherm log to the vendor");
    }
}

void note_not_taken(const settings::NotTaken& not_taken) {
    constexpr std::size_t kLongestList = 160;
    if (not_taken.names().empty()) {
        return;
    }
    std::array<char, kLongestList> line{};
    mqtt::TextWriter names(line);
    for (const char* name : not_taken.names()) {
        names.put(name);
        names.put(' ');
    }
    if (not_taken.others() != 0) {
        names.put("and ");
        names.put_whole(static_cast<std::int64_t>(not_taken.others()));
        names.put(" more");
    }
    note_mqtt("config: not taken: ", names.text().value_or("many"));
}

}  // namespace

void Commands::take(const MessagePart& part) {
    const std::optional<mqtt::Received> message = parts_.add(part);
    if (message.has_value()) {
        carry_out(*message);
    } else if (parts_.is_too_long()) {
        note_mqtt_topic("message is too long and was dropped: ", part.topic);
    }
}

/// What could not be stored must not act either, as with `/save-config`: it would be lost at the next start.
[[gnu::noinline]] mqtt::Order Commands::take_message(MainLoop& main, const mqtt::Received& message) {
    const OwnSettingsBefore before(main.settings());
    const bool with_id = main.settings().get<settings::Id::MqttIdTopics>();
    const mqtt::Recipient recipient{
        .id = id_,
        .had_id_at_start = with_id,  // these two only matter to the behaviour of the original (B141)
        .schedule_had_id = with_id,
        .hold = live_.hold.mode,
    };
    mqtt::Order order = mqtt::take_message(main.settings(), recipient, message, live_.boiler, fixes_);
    if (!main.own_settings_are_stored()) {
        note_lost(before.put_back(main.settings()), order.config.not_taken);
    }
    return order;
}

/// The part that belongs to the main loop.
[[gnu::noinline]] mqtt::Order Commands::execute(MainLoop& main, const mqtt::Received& message) {
    main.read(live_);
    mqtt::Order order = take_message(main, message);
    follow(main, order, message.retained);
    if (order.kind == Kind::IntegralMessage) {
        main.take_integral_message(message.payload);
    } else if (order.kind == Kind::Config) {
        follow_config(main, order);
    } else if (order.kind == Kind::Hold || (order.kind == Kind::EndBoost && live_.hold.mode == HoldMode::Boost)) {
        order.refusal = main.hold(order.hold);
    }
    return order;
}

void Commands::carry_out(const mqtt::Received& message) {
    mqtt::Order order;
    const bool is_done = unit_->in_main_loop([&](MainLoop& main) { order = execute(main, message); });
    if (!is_done) {
        note_mqtt_topic("the main loop had no time, dropped: ", message.topic);
        return;
    }
    if (order.refusal != settings::Refusal::None) {
        note_mqtt("refused: ", settings::text_of(order.refusal));
    }
    if (order.number_ignored) {
        note_mqtt_topic("not a number, or not an allowed one: ", message.topic);
    }
    if (order.kind == Kind::KeptCommand) {
        note_mqtt_topic(kIgnoredAsKept, message.topic);
    }
    if (order.kind == Kind::Config) {
        note_not_taken(order.config.not_taken);
        set_password(order.config);
    }
}

/// The hash takes too long for the main loop. All sessions of the web page end with the old one.
void Commands::set_password(const settings::ConfigOutcome& config) {
    if (!config.new_password.has_value()) {
        return;
    }
    const PasswordHash::Text hash = text_of(new_password_hash(*crypto_, *config.new_password));
    bool is_stored = false;
    const bool is_done = unit_->in_main_loop([&](MainLoop& main) {
        is_stored = settings::store_password_hash(main.settings(), config, {hash.data(), hash.size()});
    });
    if (!is_done || !is_stored) {
        note_mqtt("config: the password could not be stored");
    }
}

}  // namespace ot3::network
