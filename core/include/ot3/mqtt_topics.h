#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

/// Topics of the user's own broker (spec 03d, 4.1, 4.2 and 4.6). They must stay exactly as they are: the entities,
/// history and automations of the users hang on them.
namespace ot3::mqtt {

inline constexpr std::size_t kMacLength = 6;
using MacAddress = std::array<std::uint8_t, kMacLength>;

/// The names that are made of the MAC address.
class DeviceId {
public:
    explicit DeviceId(const MacAddress& mac);

    /// 12 upper-case hexadecimal digits: `<ID>` in the topics and unique IDs.
    [[nodiscard]] std::string_view text() const { return {digits_.data(), digits_.size()}; }
    /// The same with colons, for the login at the broker.
    [[nodiscard]] std::string_view client_id() const { return {with_colons_.data(), with_colons_.size()}; }

private:
    static constexpr std::size_t kDigits = 2 * kMacLength;
    static constexpr std::size_t kColons = kMacLength - 1;

    std::array<char, kDigits> digits_{};
    std::array<char, kDigits + kColons> with_colons_{};
};

/// The name of one topic. All of them are made of constants and the device ID, so they always fit.
class Topic {
public:
    static constexpr std::size_t kLongest = 96;

    explicit Topic(std::string_view beginning) { add(beginning); }
    Topic& add(std::string_view part);
    [[nodiscard]] std::string_view view() const { return {characters_.data(), length_}; }

private:
    std::array<char, kLongest> characters_{};
    std::size_t length_ = 0;
};

/// All topics but those of the discovery. `with_id`: setting `mqttIdTopics`. Only refers to the ID.
class Topics {
public:
    Topics(const DeviceId& id, bool with_id) : id_(&id), with_id_(with_id) {}

    [[nodiscard]] const DeviceId& id() const { return *id_; }
    [[nodiscard]] bool have_id() const { return with_id_; }
    /// What `~` stands for in the spec and in the discovery messages.
    [[nodiscard]] Topic base() const;

    [[nodiscard]] Topic state() const;
    [[nodiscard]] Topic schedule() const;
    [[nodiscard]] Topic availability() const;
    [[nodiscard]] Topic opentherm_log() const;
    [[nodiscard]] Topic command(std::string_view name) const;
    /// What to subscribe to for the commands.
    [[nodiscard]] Topic all_commands() const;
    /// The retained PID integral, sent and listened to. Always with the ID.
    [[nodiscard]] Topic integral() const;

private:
    [[nodiscard]] Topic below_base(std::string_view middle, std::string_view end = {}) const;

    const DeviceId* id_;
    bool with_id_;
};

/// What a message from the broker is about.
enum class Incoming : std::uint8_t {
    HeatingMode,
    ManualMode,
    RoomSetpoint,
    ManualSetpoint,
    HotWaterMode,
    HotWaterSetpoint,
    ChMax,
    MaxModulation,
    RoomSource,
    RoomTemperature,
    OutsideTemperature,
    Schedule,
    Config,
    DisplayOn,
    DisplayDim,
    DisplayOff,
    Integral,
    Boost,   ///< this and the next two: see MqttDeviations::boost_from_mqtt
    Preset,  ///< boost, away, vacation or none
    Hold,    ///< with the fields of `/hold`
};

/// Which topics are listened to: with the ID or without it. The integral always comes with the ID.
struct Listening {
    bool with_id = true;
    bool outside_with_id = true;   ///< of the command `outside_temperature`
    bool schedule_with_id = true;  ///< of the command `schedule`
};

/// Nothing if the topic is none of ours.
[[nodiscard]] std::optional<Incoming> read_topic(std::string_view topic, const DeviceId& id,
                                                 const Listening& listening);

}  // namespace ot3::mqtt
