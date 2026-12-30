#include "ot3/mqtt_topics.h"

#include <algorithm>
#include <span>

namespace ot3::mqtt {

namespace {

constexpr std::string_view kBase = "diyless_thermostat";
constexpr std::string_view kProperties = "/things/thermostat/properties";
constexpr std::string_view kCommands = "/cmnd";
constexpr std::string_view kIntegral = "/iterm";

struct CommandName {
    std::string_view name;
    Incoming meaning = Incoming::HeatingMode;
};

constexpr std::array kCommandNames = {
    CommandName{"mode", Incoming::HeatingMode},
    CommandName{"mode_manual", Incoming::ManualMode},
    CommandName{"targetTemperature", Incoming::RoomSetpoint},
    CommandName{"targetTemperature_manual", Incoming::ManualSetpoint},
    CommandName{"DHWMode", Incoming::HotWaterMode},
    CommandName{"DHWSetpoint", Incoming::HotWaterSetpoint},
    CommandName{"chmax", Incoming::ChMax},
    CommandName{"max_modulation", Incoming::MaxModulation},
    CommandName{"tempSource", Incoming::RoomSource},
    CommandName{"temperature", Incoming::RoomTemperature},
    CommandName{"outside_temperature", Incoming::OutsideTemperature},
    CommandName{"schedule", Incoming::Schedule},
    CommandName{"config", Incoming::Config},
    CommandName{"btnDisplayOn", Incoming::DisplayOn},
    CommandName{"btnDisplayDimOn", Incoming::DisplayDim},
    CommandName{"btnDisplayOff", Incoming::DisplayOff},
    CommandName{"boost", Incoming::Boost},
    CommandName{"preset", Incoming::Preset},
    CommandName{"hold", Incoming::Hold},
};

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

/// Removes the beginning if it is there.
[[gnu::noinline]] bool take(std::string_view& text, std::string_view beginning) {
    if (!text.starts_with(beginning)) {
        return false;
    }
    text.remove_prefix(beginning.size());
    return true;
}

/// Writes the two digits of a byte.
[[gnu::noinline]] void put_digits(std::span<char> target, std::size_t place, unsigned byte) {
    constexpr std::string_view kDigitNames = "0123456789ABCDEF";
    constexpr unsigned kDigitBits = 4;
    constexpr unsigned kDigitMask = 0xF;
    target[place] = kDigitNames[byte >> kDigitBits];
    target[place + 1] = kDigitNames[byte & kDigitMask];
}

[[gnu::noinline]] std::optional<Incoming> command_named(std::string_view name) {
    const auto* const command = std::ranges::find(kCommandNames, name, &CommandName::name);
    return command == kCommandNames.end() ? std::nullopt : std::optional(command->meaning);
}

bool needs_id(Incoming command, const Listening& listening) {
    switch (command) {
        case Incoming::OutsideTemperature:
            return listening.outside_with_id;
        case Incoming::Schedule:
            return listening.schedule_with_id;
        default:
            return listening.with_id;
    }
}

}  // namespace

DeviceId::DeviceId(const MacAddress& mac) {
    constexpr std::size_t kPairWithColon = 3;
    with_colons_.fill(':');
    std::size_t pair = 0;
    for (const std::uint8_t byte : mac) {
        put_digits(digits_, pair * 2, byte);
        put_digits(with_colons_, pair * kPairWithColon, byte);
        ++pair;
    }
}

Topic& Topic::add(std::string_view part) {
    const std::span<char> places(characters_);
    for (const char character : part) {
        places[length_] = character;
        ++length_;
    }
    return *this;
}

Topic Topics::base() const {
    Topic topic(kBase);
    if (with_id_) {
        topic.add("_").add(id_->text());
    }
    return topic;
}

Topic Topics::below_base(std::string_view middle, std::string_view end) const {
    Topic topic = base();
    topic.add(middle).add(end);
    return topic;
}

Topic Topics::state() const {
    return below_base("/stat", kProperties);
}

Topic Topics::schedule() const {
    Topic topic = state();
    topic.add("/schedule");
    return topic;
}

Topic Topics::availability() const {
    return below_base("/avail");
}

Topic Topics::opentherm_log() const {
    return below_base("/otlog");
}

Topic Topics::command(std::string_view name) const {
    Topic topic = below_base(kCommands, kProperties);
    topic.add("/").add(name);
    return topic;
}

Topic Topics::all_commands() const {
    return below_base(kCommands, "/#");
}

Topic Topics::integral() const {
    Topic topic(kBase);
    topic.add("_").add(id_->text()).add(kIntegral);
    return topic;
}

std::optional<Incoming> read_topic(std::string_view topic, const DeviceId& id, const Listening& listening) {
    if (!take(topic, kBase)) {
        return std::nullopt;
    }
    const bool has_id = take(topic, "_");
    if (has_id) {
        if (!take(topic, id.text())) {
            return std::nullopt;
        }
        if (topic == kIntegral) {
            return Incoming::Integral;
        }
    }
    if (!take(topic, kCommands) || !take(topic, kProperties) || !take(topic, "/")) {
        return std::nullopt;
    }
    const std::optional<Incoming> command = command_named(topic);
    return command.has_value() && has_id == needs_id(*command, listening) ? command : std::nullopt;
}

}  // namespace ot3::mqtt
