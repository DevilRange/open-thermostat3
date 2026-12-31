#pragma once

#include <cstdint>
#include <optional>

#include "ot3/control_settings.h"
#include "ot3/deviations.h"
#include "ot3/elapsed.h"
#include "ot3/sensor_rules.h"

namespace ot3::control {

struct OutsideValue {
    float value_c = 0.0F;
    bool valid = false;  ///< received, plausible and not too old
};

/// ID 27 as the OpenTherm link keeps it (spec 02, 4.7 and 4.9).
struct BoilerOutside {
    float value_c = 0.0F;  ///< 0 before the first answer and after DATA-INVALID
    bool valid = false;    ///< the last answer was READ-ACK
    bool usable = true;    ///< the capability map says probing or supported
    /// This boiler has ever sent another value than 0.0, also before a restart (`capOutSeen`). Boilers without a sensor
    /// may answer 0.0 for ever.
    bool has_sensor = false;
};

/// Last answer of a weather service. The original uses it for ever; the time limits are those of its web page.
class WeatherReport {
public:
    explicit WeatherReport(std::uint32_t limit_ms) : freshness_(limit_ms) {}

    void take(std::uint32_t now_ms, float temperature_c, float feels_like_c);
    /// To be called in every settings pass.
    void update(std::uint32_t now_ms) { freshness_.update(now_ms); }

    [[nodiscard]] OutsideValue value(bool feels_like) const;
    /// See Freshness::age_ms().
    [[nodiscard]] std::optional<std::uint32_t> age_ms(std::uint32_t now_ms) const { return freshness_.age_ms(now_ms); }

private:
    Freshness freshness_;
    float temperature_c_ = 0.0F;
    float feels_like_c_ = 0.0F;
};

struct OutsideReadings {
    OutsideValue external;
    BoilerOutside boiler;
    OutsideValue pushed;
    OutsideValue diyless;
    OutsideValue weather_api;
    OutsideValue open_weather_map;
};

/// Outside temperature from the chosen source, NaN if unknown (spec 01, 4.4).
[[nodiscard]] float select_outside(const SensorSettings& settings, const OutsideReadings& readings,
                                   const Deviations& deviations);

/// The outside temperature the heating curve works with (spec 01, 8.4; `curveOutsideTemp` and `curveOutsideState` of
/// the web page).
struct CurveOutside {
    enum class Origin : std::uint8_t { None, Live, Last, Assumed };

    float value_c = 0.0F;  ///< NaN = none, the curve is off
    Origin origin = Origin::Live;
};

/// True if the curve can go on without a value from this source, see OutsideBridge.
[[nodiscard]] bool has_substitute(OutsideSource source);

/// Keeps the heating curve going while the outside temperature is unknown: the last value for a limited time, then a
/// fixed one. After a start it waits for a first value as long as the source may need; not with the vendor's weather
/// service, which nobody asks. Only for a source that has_substitute().
/// With the boiler's sensor it goes on only if the last value came from the boiler. Many boilers have no such sensor:
/// with them the curve stays off until another source is chosen, as in the original, and does not begin to heat by
/// itself (docs/design-decisions.md, 1).
class OutsideBridge {
public:
    explicit OutsideBridge(const Deviations& deviations)
        : vendor_weather_is_asked_(!deviations.boiler_instead_of_vendor_weather),
          lost_boiler_value_is_bridged_(deviations.lost_boiler_value_bridged) {}

    /// Nobody asks MQTT and weather services in this start: there is no first value of theirs to wait for.
    void leave_out_network(bool is_left_out) { network_is_left_out_ = is_left_out; }

    /// To be called in every settings pass. `outside_c`: from `select_outside`, NaN if unknown. `cannot_answer`: it is
    /// no use to wait for a first value (B181).
    void update(std::uint32_t now_ms, OutsideSource source, float outside_c, bool cannot_answer = false);

    [[nodiscard]] CurveOutside curve() const;

private:
    enum class Value : std::uint8_t { Never, Valid, Lost };

    [[nodiscard]] bool is_bridged() const;

    bool vendor_weather_is_asked_;
    bool lost_boiler_value_is_bridged_;
    bool network_is_left_out_ = false;
    std::optional<OutsideSource> source_;
    Value value_ = Value::Never;
    bool time_is_over_ = false;  // for the first value or for the last one
    bool last_is_of_boiler_ = false;
    float last_c_ = 0.0F;
    std::uint32_t since_ms_ = 0;
};

}  // namespace ot3::control
