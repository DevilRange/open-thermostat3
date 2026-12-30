#include "ot3/mqtt_announcement.h"

#include <array>

namespace ot3::mqtt {

namespace {

/// What the device is, not who wrote the firmware. New entities get their names from it.
constexpr std::array kDeviceTexts = {
    FixedText{.name = "name", .value = "DIYLESS Thermostat 3"},
    FixedText{.name = "mf", .value = "DIYLESS"},
    FixedText{.name = "mdl", .value = "Thermostat 3"},
};

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

}  // namespace

Announcement::Announcement(const Topics& topics, const Origin& origin, std::span<char> buffer)
    : topics_(&topics), origin_(&origin), json_(buffer) {
    json_.open('{');
}

[[gnu::noinline]] void Announcement::text(std::string_view name, std::string_view value) {
    json_.name(name).text(value);
}

[[gnu::noinline]] void Announcement::texts(std::span<const FixedText> members) {
    for (const FixedText& fixed : members) {
        text(fixed.name, fixed.value);
    }
}

[[gnu::noinline]] void Announcement::flag(std::string_view name, bool value) {
    json_.name(name).flag(value);
}

void Announcement::text_if_any(std::string_view name, std::string_view value) {
    if (!value.empty()) {
        text(name, value);
    }
}

void Announcement::command(std::string_view name, std::string_view key) {
    json_.name(name).joined_text("~/cmnd/things/thermostat/properties/", key, "", "");
}

void Announcement::value_template(std::string_view name, std::string_view key) {
    json_.name(name).joined_text("{{value_json.", key, "}}", "");
}

void Announcement::text_template(std::string_view name, std::string_view key) {
    json_.name(name).joined_text("{{value_json.", key, " or None}}", "");
}

void Announcement::state_topic(std::string_view name) {
    text(name, "~/stat/things/thermostat/properties");
}

void Announcement::state(std::string_view topic_name, std::string_view template_name, std::string_view key) {
    state_topic(topic_name);
    value_template(template_name, key);
}

void Announcement::short_availability() {
    availability_topic("avty_t");
    text("pl_avail", "online");
    text("pl_not_avail", "offline");
    value_template("availability_template", name_of(Group::Climate));
}

void Announcement::availability(Group group) {
    json_.name("availability").open('{');
    availability_topic("topic");
    value_template("value_template", name_of(group));
    json_.close('}');
}

void Announcement::ids(std::string_view prefix, std::string_view underscore, std::string_view object) {
    json_.name("unique_id").joined_text(prefix, topics_->id().text(), underscore, object);
    base_topic();
}

std::optional<std::string_view> Announcement::finish() {
    write_device();
    json_.name("o").open('{');
    text("name", origin_->name);
    if (!origin_->url.empty()) {
        text("url", origin_->url);  // Home Assistant refuses the whole announcement if this is no address
    }
    json_.close('}');
    json_.close('}');
    return json_.result();
}

[[gnu::noinline]] void Announcement::write_device_ids() {
    json_.name("ids").open('[');
    write_device_id();
    json_.close(']');
}

[[gnu::noinline]] void Announcement::write_device() {
    json_.name("dev").open('{');
    write_device_ids();
    texts(kDeviceTexts);
    text("sw", origin_->version);
    json_.name("sn");
    write_device_id();
    json_.close('}');
}

}  // namespace ot3::mqtt
