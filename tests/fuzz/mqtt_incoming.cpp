#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/json_reader.h"
#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_state.h"

namespace {

using namespace ot3;
using ot3::test::Accepted;
using ot3::test::require;
using settings::Id;
using enum ot3::JsonReading;

Accepted setting_changed("setting changed by a message of its own");
Accepted config_taken("setting changed by a configuration");
Accepted schedule_taken("schedule taken");
Accepted temperature_taken("temperature taken");
Accepted hold_wished("hold wished for");

constexpr std::array<std::string_view, 19> kCommands = {"mode",
                                                        "mode_manual",
                                                        "targetTemperature",
                                                        "targetTemperature_manual",
                                                        "DHWMode",
                                                        "DHWSetpoint",
                                                        "chmax",
                                                        "max_modulation",
                                                        "tempSource",
                                                        "temperature",
                                                        "outside_temperature",
                                                        "schedule",
                                                        "config",
                                                        "btnDisplayOn",
                                                        "btnDisplayDimOn",
                                                        "btnDisplayOff",
                                                        "boost",
                                                        "preset",
                                                        "hold"};

/// What the schedule does with a new room setpoint.
void store_setpoint(const mqtt::Order& order, settings::Settings& settings) {
    if (order.kind == mqtt::Order::Kind::RoomSetpoint) {
        settings.set<Id::RoomSp>(order.temperature_c);
    }
}

/// What the schedule relies on.
void check_hold(const mqtt::Order& order, bool retained) {
    constexpr std::uint32_t kNinetyDays = 129'600;
    using Kind = mqtt::Order::Kind;
    const bool is_wish = order.kind == Kind::Hold || order.kind == Kind::EndBoost;
    require(!is_wish || (!retained && order.refusal == settings::Refusal::None));
    require(order.kind != Kind::EndBoost || order.hold.mode == schedule::HoldMode::Off);
    require(order.kind != Kind::KeptCommand || retained);
    require(order.hold.mode <= schedule::HoldMode::Vacation && order.hold.minutes <= kNinetyDays);
    const float temperature_c = order.hold.temperature_c.value_or(0.0F);
    require(temperature_c - temperature_c == 0.0F);  // finite
}

/// One message. The first byte chooses a known topic or takes the topic from the input, up to the first line feed. It
/// also decides whether the broker had kept the message and which hold runs.
void send(settings::Settings& settings, mqtt::Recipient recipient, std::string_view input,
          const mqtt::MqttDeviations& fixes) {
    if (input.empty()) {
        return;
    }
    const auto choice = static_cast<unsigned char>(input[0]);
    input.remove_prefix(1);
    std::string topic;
    if (choice < 2 * kCommands.size()) {
        const mqtt::Topics topics(recipient.id, choice < kCommands.size());
        topic = topics.command(kCommands[choice % kCommands.size()]).view();
    } else {
        topic = input.substr(0, input.find('\n'));
        input.remove_prefix(std::min(input.size(), topic.size() + 1));
        if (choice % 2 == 0) {
            topic = std::string(mqtt::Topics(recipient.id, true).base().view()) + topic;
        }
    }
    const bool retained = choice % 5 == 0;
    recipient.hold = static_cast<schedule::HoldMode>(input.size() % 4);
    const std::uint32_t before = settings.revision();
    const std::string schedule_before(settings.get<Id::Schedule>());
    const mqtt::Order order = mqtt::take_message(settings, recipient, {topic, input, retained}, link::BoilerModel{},
                                                 {.mqtt = fixes, .settings = {}, .schedule = {}});
    check_hold(order, retained);
    using Kind = mqtt::Order::Kind;
    setting_changed.count_if(order.kind == Kind::None && settings.revision() != before);
    config_taken.count_if(order.kind == Kind::Config && settings.revision() != before);
    schedule_taken.count_if(settings.get<Id::Schedule>() != schedule_before);
    hold_wished.count_if(order.kind == Kind::Hold);
    require(order.kind == Kind::None || order.kind == Kind::Config || settings.revision() == before);
    const bool is_ours = mqtt::read_topic(topic, recipient.id, {true, true, true}).has_value() ||
                         mqtt::read_topic(topic, recipient.id, {false, false, false}).has_value();
    require(is_ours || (order.kind == Kind::None && settings.revision() == before));
    require(input.size() <= mqtt::kLongestIncoming || settings.revision() == before);
    const bool is_temperature = order.kind == Kind::RoomTemperature || order.kind == Kind::OutsideTemperature ||
                                order.kind == Kind::RoomSetpoint;
    require(is_temperature || order.temperature_c == 0.0F);
    temperature_taken.count_if(is_temperature);
    require(order.temperature_c - order.temperature_c == 0.0F);  // finite
    store_setpoint(order, settings);
}

constexpr bool is_within(float value, float lowest, float highest) {
    return value >= lowest && value <= highest;
}

/// The messages are separated by a zero byte.
void send_all(std::string_view input, const mqtt::MqttDeviations& fixes) {
    const auto settings = std::make_unique<settings::Settings>();
    const mqtt::Recipient recipient{.id = mqtt::DeviceId({0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6}),
                                    .hold = schedule::HoldMode::Off};
    while (!input.empty()) {
        const std::size_t end = std::min(input.find('\0'), input.size());
        const std::string_view message = input.substr(0, end);
        send(*settings, recipient, message, fixes);
        input.remove_prefix(std::min(end + 1, input.size()));
    }
    const std::string_view mode = settings->get<Id::ChMode>();
    require(mode == "off" || mode == "heat" || mode == "cool" || mode == "manual");
    require(settings->get<Id::ModLevel>() >= 0 && settings->get<Id::ModLevel>() <= 255);
    if (fixes.modulation_range_checked) {
        require(settings->get<Id::ModLevel>() <= 100);
    }

    // Whatever was accepted, the messages for Home Assistant stay valid.
    const auto buffer = std::make_unique<std::array<char, 32768>>();
    const auto state = mqtt::write_state(recipient.id, *settings, mqtt::LiveValues{}, true, fixes, *buffer);
    require(state.has_value() && is_json(*state, AsTheOriginal));
    const auto schedule = mqtt::write_schedule(*settings, *buffer);
    require(schedule.has_value() && is_json(*schedule, AsTheOriginal));
}

/// One setpoint alone: with B60 it is within the announced range, whatever the text was.
void send_setpoint(std::string_view payload) {
    const auto settings = std::make_unique<settings::Settings>();
    const mqtt::Recipient recipient{.id = mqtt::DeviceId({1, 2, 3, 4, 5, 6}), .hold = schedule::HoldMode::Off};
    for (const std::string_view command : {"targetTemperature", "targetTemperature_manual", "DHWSetpoint"}) {
        const mqtt::Topic topic = mqtt::Topics(recipient.id, true).command(command);
        store_setpoint(mqtt::take_message(*settings, recipient, {topic.view(), payload, false}, {}, {}), *settings);
    }
    require(is_within(settings->get<Id::RoomSp>(), 5.0F, 30.0F));
    require(is_within(settings->get<Id::ManualSetpoint>(), 10.0F, 80.0F));
    require(is_within(settings->get<Id::DhwSp>(), 30.0F, 80.0F));
}

}  // namespace

/// The input is a list of messages for one thermostat, which gets them once as the original and once with every fix.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string input(data, data + size);
    send_all(input, std::bit_cast<mqtt::MqttDeviations>(std::array<bool, sizeof(mqtt::MqttDeviations)>{}));
    send_all(input, {});
    send_setpoint(input);
    return 0;
}
