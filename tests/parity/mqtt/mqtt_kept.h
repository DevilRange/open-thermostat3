#pragma once

#include <algorithm>
#include <set>
#include <string>
#include <string_view>

#include "mqtt_versions.h"

/// What a broker holds after the messages of two versions. Some fixes only change when and how messages are sent; what
/// the broker holds afterwards then has to be the same. This finds where it is not.
namespace ot3::test {

/// What has happened so far to the texts of the announcements.
struct Causes {
    bool topics_changed = false;   ///< `mqttIdTopics`
    bool limits_changed = false;   ///< of the boiler, or not known
    bool cooling_changed = false;  ///< whether the boiler can cool
    bool cool_without_support = false;
};

inline bool has(const Fixes& fixes, Fix fix) {
    return fixes.test(static_cast<std::size_t>(fix));
}

inline void replace_all(std::string& text, std::string_view old, std::string_view replacement) {
    for (std::size_t i = text.find(old); i != std::string::npos; i = text.find(old, i + replacement.size())) {
        text.replace(i, old.size(), replacement);
    }
}

/// The members that F09 adds to the state while there is no hold.
inline constexpr std::string_view kNoHold = R"(,"holdMode":"off","holdSetpoint":null,"holdUntil":null)";

/// The state without the member that decision 65 adds while the heating curve can be without an outside temperature.
inline std::string without_curve_outside(std::string state) {
    const std::size_t begin = state.find(R"(,"curveOutsideState":")");
    if (begin != std::string::npos) {
        const std::size_t end = std::min(state.find_first_of(",}", begin + 1), state.size());
        state.erase(begin, end - begin);
    }
    return state;
}

/// The message without what B50, B51 and F09 add to it: the mark of a retained availability, the own key of the pushed
/// outside temperature and the four entities that point to it, and the presets of the room climate.
inline std::string without_additions(const Fixes& fixes, const std::string& topic, std::string message) {
    const bool is_availability = topic.ends_with("/avail");
    if (has(fixes, Fix::B50) && is_availability && message.starts_with(kRetainedMark)) {
        message.erase(0, kRetainedMark.size());
    }
    if (has(fixes, Fix::B51) && is_availability) {
        replace_all(message, R"(,"mqttOutSensor":"online")", "");
        replace_all(message, R"(,"mqttOutSensor":"offline")", "");
    }
    if (has(fixes, Fix::B51) && topic.find("/mqttOutSen") != std::string::npos) {
        replace_all(message, "mqttOutSensor", "mqttSensor");
    }
    if (has(fixes, Fix::F09) && topic.ends_with("/ch_auto/config")) {
        const std::size_t presets = message.find(R"(,"preset_modes":)");
        message.erase(std::min(presets, message.size()), message.find(R"(,"dev":)") - presets);
    }
    return message;
}

/// The message of the original as the fixed version has to have it: with B59 the button that turns the screen off is
/// always available, with B172 the fault flags are no number, and unknown without a fault, with 3d-16 the link to
/// the boiler is available without the boiler, with 3d-17 the
/// vendor's weather service has no entities, with F04 the entity of the built-in sensor reads the value that is there
/// with every source.
inline std::string as_fixed(const Fixes& fixes, const std::string& topic, std::string message) {
    if (has(fixes, Fix::B59) && topic.ends_with("/avail")) {
        replace_all(message, R"("screenOff":"offline")", R"("screenOff":"online")");
    }
    if (has(fixes, Fix::B172) && topic.ends_with("/otFaultFlags/config")) {
        replace_all(message, R"(,"state_class":"measurement")", "");
        replace_all(message, R"(,"suggested_display_precision":0)", "");
        replace_all(message, "{{value_json.FaultFlags}}", "{{value_json.FaultFlags or None}}");
    }
    if (has(fixes, Fix::Link) && topic.ends_with("/otConnState/config")) {
        replace_all(message, "{{value_json.ot}}", "{{value_json.climate}}");
    }
    if (has(fixes, Fix::Weather) && topic.find("/dlOutSen") != std::string::npos) {
        return "";
    }
    if (has(fixes, Fix::F04) && topic.ends_with("/intSenTemp/config")) {
        replace_all(message, "{{value_json.intSenTemp}}", "{{value_json.SensorInt | default(none)}}");
    }
    return message;
}

/// Whether a fix explains that the broker holds another text on this topic.
inline bool may_differ(const Fixes& fixes, const std::string& topic, const std::string& fixed, const Causes& causes) {
    if (topic.ends_with("/avail")) {
        return has(fixes, Fix::B50) && causes.topics_changed && fixed.empty();
    }
    if (topic.ends_with("/boost/config")) {
        return has(fixes, Fix::F09);
    }
    if (topic.ends_with("/outsideFallback/config")) {
        return has(fixes, Fix::D65);
    }
    // The original announces a change of the boiler only with the next change of a setting.
    const bool is_told_at_once = has(fixes, Fix::B54) || has(fixes, Fix::B53);
    if (topic.ends_with("/ch_manual/config") && causes.limits_changed && is_told_at_once) {
        return true;
    }
    return topic.ends_with("/ch_auto/config") &&
           ((causes.cooling_changed && is_told_at_once) || (causes.cool_without_support && has(fixes, Fix::B61)));
}

/// The first topic of this kind that differs without a reason; empty if there is none. After a message that the library
/// refused nothing is expected of its topic until the next one.
inline std::string unexplained_topic(const Fixes& fixes, Kind kind, const Version& original, const Version& fixed,
                                     const Causes& causes) {
    std::set<std::string> topics;
    for (const Version* version : {&original, &fixed}) {
        for (const auto& [topic, message] : version->kept()) {
            topics.insert(topic);
        }
    }
    for (const std::string& topic : topics) {
        if (kind_of(topic) != kind || original.is_refused(topic) || fixed.is_refused(topic)) {
            continue;
        }
        const std::string message = without_additions(fixes, topic, fixed.kept_on(topic));
        if (message != as_fixed(fixes, topic, original.kept_on(topic)) && !may_differ(fixes, topic, message, causes)) {
            return topic;
        }
    }
    return {};
}

}  // namespace ot3::test
