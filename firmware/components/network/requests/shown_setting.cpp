#include "shown_setting.h"

#include <bit>
#include <variant>

namespace ot3::network {

namespace {

using settings::Settings;

void write_value(JsonPrinter& json, std::string_view name, const settings::Value& value) {
    if (const auto* const number = std::get_if<float>(&value)) {
        json.number(name, *number);
    } else if (const auto* const text = std::get_if<std::string_view>(&value)) {
        json.text(name, *text);
    } else if (const auto* const byte = std::get_if<std::uint8_t>(&value)) {
        json.whole(name, *byte);
    } else if (const auto* const whole = std::get_if<std::int32_t>(&value)) {
        json.whole(name, *whole);
    } else {
        json.flag(name, value == settings::Value(true));
    }
}

}  // namespace

float offset_k(std::uint8_t stored_steps) {
    constexpr float kStepsPerK = 20.0F;
    return static_cast<float>(std::bit_cast<std::int8_t>(stored_steps)) / kStepsPerK;
}

void write_setting(JsonPrinter& json, const Settings& settings, const ShownSetting& field) {
    const settings::Value value = settings.value(field.id);
    if (const auto* const steps = std::get_if<std::uint8_t>(&value);
        field.shown == Shown::OffsetInK && steps != nullptr) {
        json.number(field.name, offset_k(*steps));
    } else if (field.shown == Shown::WhetherFilled) {
        json.flag(field.name, value != settings::Value(std::string_view()));
    } else {
        write_value(json, field.name, value);
    }
}

void write_fallback(JsonPrinter& json, const RoomSensorReadings& sensor) {
    if (sensor.fallback.active) {
        json.whole("roomFallbackMin", sensor.fallback.minutes);
    }
}

}  // namespace ot3::network
