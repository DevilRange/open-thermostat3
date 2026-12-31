#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/mqtt_announcement.h"
#include "ot3/mqtt_deviations.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_ranges.h"
#include "ot3/mqtt_topics.h"
#include "ot3/settings.h"

/// The messages that make Home Assistant create the entities (spec 03d, 4.7). All are retained.
namespace ot3::mqtt {

/// Empty retained messages, sent first: they remove the entities of old versions.
inline constexpr std::size_t kWithdrawals = 3;
[[nodiscard]] Topic withdrawal_topic(std::size_t index);

/// 3 climate entities, 1 switch, 64 sensors, 3 buttons.
inline constexpr std::size_t kAnnouncements = 71;
/// Behind them come ours: the switch "Boost" (F09), the sensors for the fallback of the room sensor (F01) and of the
/// outside temperature, the removal of our old entity for the built-in sensor (F04) and the two of burner protection
/// (F05).
inline constexpr std::size_t kOwnAnnouncements = 6;
inline constexpr std::size_t kBurnerAnnouncements = 2;  ///< the last ones

/// Everything that the messages depend on and that can change while the thermostat runs.
struct AnnouncedFacts {
    SetpointRange room;
    float room_step_k = 0.0F;
    SetpointRange manual;
    std::uint32_t expire_after_s = 0;      ///< a sensor without a message for so long has no value
    bool cooling = false;                  ///< the mode `cool` can be chosen
    bool topics_have_id = false;           ///< setting `mqttIdTopics`
    bool outside_has_own_group = false;    ///< see group_in_use
    bool texts_are_text = false;           ///< see MqttDeviations::fault_flags_are_text
    bool boost = false;                    ///< see MqttDeviations::boost_from_mqtt
    bool room_fallback = false;            ///< setting `sensorFallback` (F01)
    bool outside_fallback = false;         ///< see tells_outside_fallback
    bool builtin_with_any_source = false;  ///< see Deviations::builtin_always_read (F04); the session fills it in
    bool link_state_told = false;          ///< see MqttDeviations::link_state_told
    bool vendor_weather_removed = false;   ///< see MqttDeviations::vendor_weather_removed
    bool burner_protection = false;        ///< it is on, and that it is announced has been stored
    bool burner_was_announced = false;     ///< see LiveValues

    friend bool operator==(const AnnouncedFacts&, const AnnouncedFacts&) = default;
};
[[nodiscard]] AnnouncedFacts facts_to_announce(const settings::Settings& settings, const LiveValues& live,
                                               const MqttDeviations& fixes);

/// Writes the announcements one at a time; `index` is below kAnnouncements + kOwnAnnouncements. The device ID and the
/// origin have to outlive it.
class Announcer {
public:
    Announcer(const DeviceId& id, const Origin& origin, const AnnouncedFacts& facts)
        : topics_(id, facts.topics_have_id), origin_(&origin), facts_(facts) {}

    [[nodiscard]] Topic topic(std::size_t index) const;
    /// Whether there is such an entity now. Those of the original always are, but for its weather service.
    [[nodiscard]] bool is_offered(std::size_t index) const;
    /// Whether the broker may have it although it is not offered: the old one for the built-in sensor, which an earlier
    /// version of ours announced, and those of burner protection, after a restart.
    [[nodiscard]] bool may_be_left(std::size_t index) const;
    /// The message, or nothing if the buffer is too small. An entity that is not offered has an empty one, which
    /// removes it.
    [[nodiscard]] std::optional<std::string_view> message(std::size_t index, std::span<char> buffer) const;

private:
    Topics topics_;
    const Origin* origin_;
    AnnouncedFacts facts_;
};

}  // namespace ot3::mqtt
