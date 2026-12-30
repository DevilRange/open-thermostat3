#pragma once

#include <optional>
#include <span>
#include <string_view>

#include "ot3/mqtt_availability.h"
#include "ot3/mqtt_text.h"
#include "ot3/mqtt_topics.h"

namespace ot3::mqtt {

/// The first part of the ID of the device and of most unique IDs. Home Assistant finds the known device by it.
inline constexpr std::string_view kDevicePrefix = "diyless_";

/// Who made the firmware. The original names its vendor.
struct Origin {
    std::string_view name;
    std::string_view url;
    std::string_view version;  ///< of the firmware
};

/// A member whose text never changes.
struct FixedText {
    std::string_view name;
    std::string_view value;
};

/// One message of the discovery while it is written (spec 03d, 4.7). The topics, the origin and the buffer have to
/// outlive it.
class Announcement {
public:
    Announcement(const Topics& topics, const Origin& origin, std::span<char> buffer);

    JsonWriter& member(std::string_view name) { return json_.name(name); }
    void text(std::string_view name, std::string_view value);
    void text_if_any(std::string_view name, std::string_view value);
    void texts(std::span<const FixedText> members);
    void flag(std::string_view name, bool value);
    void topic(std::string_view name, const Topic& value) { text(name, value.view()); }
    /// The topic of a command, in the form that climates and switches use.
    void command(std::string_view name, std::string_view key);
    /// Where Home Assistant finds a value in the state message.
    void value_template(std::string_view name, std::string_view key);
    /// Home Assistant shows an empty text as unknown.
    void text_template(std::string_view name, std::string_view key);
    /// The topic of the state message, in the form that climates and switches use.
    void state_topic(std::string_view name);
    /// Both for one value.
    void state(std::string_view topic_name, std::string_view template_name, std::string_view key);

    /// The form that climates and switches use.
    void short_availability();
    void availability(Group group);
    /// `object`: empty, or the end of the ID with its underscore in front.
    void ids(std::string_view prefix, std::string_view underscore, std::string_view object);

    /// Adds the device and the origin and closes the message. Nothing if the buffer is too small.
    [[nodiscard]] std::optional<std::string_view> finish();

private:
    [[gnu::noinline]] void availability_topic(std::string_view name) { topic(name, topics_->availability()); }
    [[gnu::noinline]] void base_topic() { topic("~", topics_->base()); }
    void write_device();
    void write_device_ids();
    void write_device_id() { json_.joined_text(kDevicePrefix, topics_->id().text(), "", ""); }

    const Topics* topics_;
    const Origin* origin_;
    JsonWriter json_;
};

}  // namespace ot3::mqtt
