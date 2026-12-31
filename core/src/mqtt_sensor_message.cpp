#include "ot3/mqtt_sensor_message.h"

namespace ot3::mqtt {

namespace {

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

[[gnu::noinline]] void write_class(Announcement& out, const Entity& entity, bool as_text) {
    out.flag("enabled_by_default", true);
    out.text_if_any("device_class", entity.quantity.device_class);
    if (!as_text) {
        out.text("state_class", "measurement");
    }
}

[[gnu::noinline]] void write_names(Announcement& out, const Entity& entity) {
    out.text_if_any("unit_of_measurement", entity.quantity.unit);
    out.text("name", entity.name);
    out.text_if_any("icon", entity.icon);
}

[[gnu::noinline]] void write_entity_template(Announcement& out, std::string_view key, bool as_text) {
    if (as_text) {
        out.text_template("value_template", key);
    } else {
        out.value_template("value_template", key);
    }
}

[[gnu::noinline]] void write_state_topic(Announcement& out, const Topics& topics) {
    out.topic("state_topic", topics.state());
}

/// 3d-16: whether the boiler answers is known without the boiler too.
Group group_of(const Entity& entity, const AnnouncedFacts& facts) {
    constexpr std::string_view kLinkKey = "OTConnState";
    return facts.link_state_told && entity.key == kLinkKey ? Group::Climate
                                                           : group_in_use(entity.group, facts.outside_has_own_group);
}

[[gnu::noinline]] void write_group(Announcement& out, const Entity& entity, const AnnouncedFacts& facts) {
    out.availability(group_of(entity, facts));
}

/// F04: the built-in sensor has a value with every room source.
std::string_view key_of(const Entity& entity, const AnnouncedFacts& facts) {
    return facts.builtin_with_any_source && entity.key == kBuiltinKey ? kBuiltinWithAnySourceKey : entity.key;
}

[[gnu::noinline]] void write_entity_value(Announcement& out, const Entity& entity, std::string_view key, bool as_text) {
    write_entity_template(out, key, as_text);
    if (entity.quantity.binary) {
        out.flag("payload_on", true);
        out.flag("payload_off", false);
    } else if (!as_text) {
        out.member("suggested_display_precision").whole(entity.quantity.digits);
    }
}

}  // namespace

void write_entity(Announcement& out, const Entity& entity, const Topics& topics, const AnnouncedFacts& facts) {
    write_group(out, entity, facts);
    // Each of the two keys that a text goes without makes it a number for Home Assistant.
    const bool as_text = facts.texts_are_text && entity.quantity.is_text;
    write_class(out, entity, as_text);
    write_names(out, entity);
    write_state_topic(out, topics);
    write_entity_value(out, entity, key_of(entity, facts), as_text);
    out.ids(kDevicePrefix, "_", entity.object);
    out.member("expire_after").whole(facts.expire_after_s);
    out.text("entity_category", "diagnostic");
}

void write_outside_fallback(Announcement& out, const Topics& topics, const AnnouncedFacts& facts) {
    write_entity(out, kOutsideFallbackEntity, topics, facts);
    out.topic("json_attributes_topic", topics.state());
    out.text("json_attributes_template", kCurveOutsideAttribute);
}

}  // namespace ot3::mqtt
