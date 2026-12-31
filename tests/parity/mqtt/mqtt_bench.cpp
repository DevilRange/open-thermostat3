#include "mqtt_bench.h"

#include <doctest/doctest.h>

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>

namespace ot3::test {

using json::Value;

namespace {

/// The units have a degree sign, which Python writes as an escape that json.h does not know. This puts the character
/// itself in its place, as our messages have it.
std::string with_plain_characters(std::string text) {
    constexpr std::size_t kEscapeLength = 6;
    std::size_t place = 0;
    while ((place = text.find("\\u00", place)) != std::string::npos) {
        const std::uint32_t code = hexadecimal(std::string_view(text).substr(place + 2, 4));
        if (code >= 0x80) {
            const std::string character = {static_cast<char>(0xC0U | (code >> 6U)),
                                           static_cast<char>(0x80U | (code & 0x3FU))};
            text.replace(place, kEscapeLength, character);
        }
        ++place;
    }
    return text;
}

}  // namespace

const Value& mqtt_vectors() {
    static const Value kVectors = [] {
        std::ifstream file(std::string(OT3_VECTOR_DIR) + "/03-mqtt.json");
        if (!file) {
            throw std::runtime_error("no 03-mqtt.json");
        }
        return json::parse(with_plain_characters({std::istreambuf_iterator<char>(file), {}}));
    }();
    return kVectors;
}

void JsonComparison::same(const std::string& place, const Value& expected, const Value& actual) {
    INFO(place);
    REQUIRE(expected.type() == actual.type());
    switch (expected.type()) {
        case Value::Type::Object:
            same_members(place, expected, actual);
            return;
        case Value::Type::Array:
            REQUIRE(expected.size() == actual.size());
            for (std::size_t i = 0; i < expected.size(); ++i) {
                same(place + "[" + std::to_string(i) + "]", expected[i], actual[i]);
            }
            return;
        case Value::Type::String:
            CHECK(expected.text() == actual.text());
            break;
        case Value::Type::Number:
            // Written as the shortest text of a float.
            CHECK(static_cast<float>(expected.number()) == static_cast<float>(actual.number()));
            break;
        case Value::Type::Bool:
            CHECK(expected.number() == actual.number());
            break;
        case Value::Type::Null:
            break;
    }
    ++count_;
}

void JsonComparison::same_members(const std::string& place, const Value& expected, const Value& actual) {
    for (const auto& [name, value] : expected.members()) {
        INFO("missing: ", name);
        REQUIRE(actual.has(name));
        same(place + "." + name, value, actual[name]);
    }
    for (const auto& [name, value] : actual.members()) {
        INFO("too much: ", name);
        CHECK(expected.has(name));
    }
    CHECK(expected.members().size() == actual.members().size());
}

void JsonComparison::same_text(const std::string& place, std::string_view expected, std::string_view actual) {
    INFO(place);
    CHECK(expected == actual);
    ++count_;
}

void JsonComparison::finish(int expected_count) const {
    CHECK(count_ == expected_count);
}

Value with_changes(const Value& object, const Value& changes) {
    std::vector<std::pair<std::string, Value>> members = object.members();
    for (const auto& [name, value] : changes.members()) {
        bool replaced = false;
        for (auto& member : members) {
            if (member.first == name) {
                member.second = value;
                replaced = true;
            }
        }
        if (!replaced) {
            members.emplace_back(name, value);
        }
    }
    return Value(std::move(members));
}

void apply(settings::Settings& settings, const Value& values) {
    for (const auto& [key, value] : values.members()) {
        const std::optional<settings::Id> id = settings::find_key(key);
        if (!id.has_value()) {
            throw std::runtime_error("unknown key " + key);
        }
        settings::Value typed;
        switch (settings::type_of(*id)) {
            case settings::Type::Flag:
                typed = flag_of(value);
                break;
            case settings::Type::Byte:
                typed = value.integer<std::uint8_t>();
                break;
            case settings::Type::Whole:
                typed = value.integer<std::int32_t>();
                break;
            case settings::Type::Number:
                typed = static_cast<float>(value.number());
                break;
            case settings::Type::Text:
                typed = std::string_view(value.text());
                break;
        }
        if (!settings.set(*id, typed)) {
            throw std::runtime_error("no room for " + key);
        }
    }
}

Value value_of(const settings::Settings& settings, settings::Id id) {
    return std::visit(
        [](auto value) {
            if constexpr (std::is_same_v<decltype(value), std::string_view>) {
                return Value(std::string(value));
            } else if constexpr (std::is_same_v<decltype(value), bool>) {
                return Value(value);
            } else {
                return Value(static_cast<double>(value));
            }
        },
        settings.value(id));
}

mqtt::LiveValues live_after_start() {
    mqtt::LiveValues live;
    // The original tells its start values like values of the boiler.
    for (link::BoilerValue* const value : {&live.boiler.flow_c, &live.boiler.return_c, &live.boiler.dhw_c,
                                           &live.boiler.dhw2_c, &live.boiler.outside_c, &live.boiler.pressure_bar}) {
        value->state = link::ValueState::Valid;
    }
    live.boiler.exhaust_is_known = true;
    live.boiler.ch_upper_c = 80;
    live.boiler.ch_upper_is_known = true;
    live.boiler.max_ch_setpoint_c = 75;
    live.boiler.max_ch_setpoint_is_known = true;
    live.integral = 0.0F;
    live.integral_restored = true;
    live.outside_c = 0.0F;
    live.uptime_s = 5;
    return live;
}

void set_boiler_values(mqtt::LiveValues& live) {
    const auto valid = [](float value) { return link::BoilerValue{value, link::ValueState::Valid}; };
    live.boiler.dhw_active = true;
    live.boiler.flame = true;
    live.boiler.flow_c = valid(41.26F);
    live.boiler.pressure_bar = valid(1.44F);
    live.boiler.return_c = valid(35.5F);
    live.boiler.dhw_c = valid(48.04F);
    live.boiler.dhw2_c = valid(47.0F);
    live.boiler.outside_c = valid(3.5F);
    live.boiler.exhaust_c = 80;
    live.boiler.modulation_percent = 37;
    live.flow_setpoint_c = 45.0F;
}

std::string text_of(const std::optional<std::string_view>& message) {
    REQUIRE(message.has_value());
    return std::string(*message);
}

}  // namespace ot3::test
