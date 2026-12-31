#include "ot3/outside_temperature.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

#include "ot3/elapsed.h"
#include "ot3/fallback_limits.h"
#include "ot3/sensor_rules.h"

namespace ot3::control {

namespace {

constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();

/// The original takes 0.0 for "no value" and adds the offset before it looks.
bool has_value(const BoilerOutside& boiler, float value_c, const Deviations& deviations) {
    if (!deviations.boiler_zero_is_a_value) {
        return value_c != 0.0F;
    }
    return boiler.valid && (boiler.value_c != 0.0F || boiler.has_sensor);
}

float from_boiler(const BoilerOutside& boiler, std::int8_t offset_steps, const Deviations& deviations) {
    constexpr float kStepK = 0.05F;
    constexpr float kLowestC = -40.0F;
    constexpr float kHighestC = 50.0F;
    const float value_c = boiler.value_c + (static_cast<float>(offset_steps) * kStepK);
    const bool in_range = value_c > kLowestC && value_c < kHighestC;
    return boiler.usable && in_range && has_value(boiler, value_c, deviations) ? value_c : kUnknown;
}

/// All other sources. The original never asks whether there is a value.
float from_other(const OutsideValue& source, const Deviations& deviations) {
    return source.valid || !deviations.outside_expires ? source.value_c : kUnknown;
}

/// The source whose reading counts.
OutsideSource source_in_use(OutsideSource chosen, const Deviations& deviations) {
    return chosen == OutsideSource::Diyless && deviations.boiler_instead_of_vendor_weather ? OutsideSource::Boiler
                                                                                           : chosen;
}

bool is_boiler(OutsideSource source) {
    return source == OutsideSource::Boiler || source == OutsideSource::BoilerDefault;
}

/// How long a source may need for its first value. Nothing: without one the curve stays off.
std::optional<std::uint32_t> first_value_limit_ms(OutsideSource source, bool vendor_weather_is_asked) {
    switch (source) {
        case OutsideSource::External:
            return fallback::kWiredSensorLimitMs;
        case OutsideSource::Pushed:
            return fallback::kPushedLimitMs;
        case OutsideSource::Diyless:
            return vendor_weather_is_asked ? fallback::kDiylessWeatherLimitMs : 0;
        case OutsideSource::WeatherApi:
        case OutsideSource::OpenWeatherMap:
            return fallback::kWeatherServiceLimitMs;
        default:
            return std::nullopt;
    }
}

}  // namespace

bool has_substitute(OutsideSource source) {
    constexpr bool kIsAsked = true;  // that only changes how long it may take
    return is_boiler(source) || first_value_limit_ms(source, kIsAsked).has_value();
}

void WeatherReport::take(std::uint32_t now_ms, float temperature_c, float feels_like_c) {
    temperature_c_ = temperature_c;
    feels_like_c_ = feels_like_c;
    freshness_.value_arrived(now_ms);
}

OutsideValue WeatherReport::value(bool feels_like) const {
    return {.value_c = feels_like ? feels_like_c_ : temperature_c_, .valid = freshness_.fresh()};
}

float select_outside(const SensorSettings& settings, const OutsideReadings& readings, const Deviations& deviations) {
    switch (source_in_use(settings.outside_source, deviations)) {
        case OutsideSource::External:
            return from_other(readings.external, deviations);
        case OutsideSource::Boiler:
        case OutsideSource::BoilerDefault:
            return from_boiler(readings.boiler, settings.outside_offset_steps, deviations);
        case OutsideSource::Pushed:
            return from_other(readings.pushed, deviations);
        case OutsideSource::Diyless:
            return from_other(readings.diyless, deviations);
        case OutsideSource::WeatherApi:
            return from_other(readings.weather_api, deviations);
        case OutsideSource::OpenWeatherMap:
            return from_other(readings.open_weather_map, deviations);
        default:
            return kUnknown;
    }
}

void OutsideBridge::update(std::uint32_t now_ms, OutsideSource source, float outside_c, bool cannot_answer) {
    const bool source_changed = source_ != source;
    source_ = source;
    if (!std::isnan(outside_c)) {
        last_c_ = outside_c;
        last_is_of_boiler_ = is_boiler(source) || (source == OutsideSource::Diyless && !vendor_weather_is_asked_);
        value_ = Value::Valid;
        return;
    }
    const bool just_lost = value_ == Value::Valid;
    if (just_lost) {
        value_ = Value::Lost;
    }
    if (just_lost || (value_ == Value::Never && source_changed)) {
        since_ms_ = now_ms;
        time_is_over_ = false;
    }
    const bool cannot_come = cannot_answer || (network_is_left_out_ && source != OutsideSource::External);
    const std::uint32_t first_limit_ms =
        cannot_come ? 0 : first_value_limit_ms(source, vendor_weather_is_asked_).value_or(0);
    const std::uint32_t limit_ms = value_ == Value::Lost ? fallback::kCurveHoldMs : first_limit_ms;
    time_is_over_ = time_is_over_ || has_elapsed(now_ms, since_ms_, limit_ms);
}

bool OutsideBridge::is_bridged() const {
    if (!source_.has_value()) {
        return false;
    }
    if (is_boiler(*source_)) {
        return lost_boiler_value_is_bridged_ && value_ == Value::Lost && last_is_of_boiler_;
    }
    return has_substitute(*source_);
}

CurveOutside OutsideBridge::curve() const {
    using Origin = CurveOutside::Origin;
    if (value_ == Value::Valid) {
        return {.value_c = last_c_, .origin = Origin::Live};
    }
    const bool bridged = is_bridged();
    if (bridged && time_is_over_) {
        return {.value_c = fallback::kCurveSubstituteC, .origin = Origin::Assumed};
    }
    if (bridged && value_ == Value::Lost) {
        return {.value_c = last_c_, .origin = Origin::Last};
    }
    return {.value_c = kUnknown, .origin = Origin::None};
}

}  // namespace ot3::control
