#pragma once

#include <cstdint>

#include "ot3/hybrid_math.h"
#include "ot3/required.h"

namespace ot3::hybrid {

/// What the algorithm needs from the boiler (spec 04, 2.3).
struct BoilerSample {
    float flow_c = kNoValue;
    float return_c = kNoValue;
    float modulation_percent = kNoValue;
    float min_modulation_percent = kNoValue;
    bool flame = false;
    bool ch_active = false;
    bool hot_water_active = false;
    bool on_off_control_allowed = false;  ///< `lowLoadOk`
};

/// Boiler data as received over OpenTherm (spec 02).
struct BoilerReadings {
    float flow_c;                         ///< ID 25
    float return_c;                       ///< ID 28
    bool return_usable;                   ///< capability status of ID 28 is P or S
    std::uint8_t modulation_percent;      ///< ID 17
    std::uint8_t capacity_kw;             ///< ID 15 high byte, 0 = not known
    std::uint8_t min_modulation_percent;  ///< ID 15 low byte
    bool pump_control_off;                ///< ID 3, high byte, bit 4
    bool flame;                           ///< ID 0
    bool ch_active;                       ///< ID 0
    bool hot_water_active;                ///< ID 0
};

/// Replaces implausible readings by "not known".
[[nodiscard]] BoilerSample boiler_sample(const BoilerReadings& readings);

inline constexpr std::int8_t kHourUnknown = -1;

/// Stands for the sensor that the room value comes from now: another number, another sensor. It has no default, so that
/// nobody forgets to pass it on (B71); the original does not know it.
class RoomSensorNumber {
public:
    explicit constexpr RoomSensorNumber(std::uint32_t number) : number_(number) {}

    friend constexpr bool operator==(const RoomSensorNumber&, const RoomSensorNumber&) = default;

private:
    std::uint32_t number_ = 0;
};

/// Inputs of one call (spec 04, 2.3).
struct Inputs {
    RoomSensorNumber room_sensor;
    Required<std::uint32_t> now_ms;
    float room_c = kNoValue;  ///< filtered
    float target_c = kNoValue;
    float outside_c = kNoValue;
    BoilerSample boiler{};
    std::int8_t hour = kHourUnknown;  ///< local time, 0 to 23
    bool sensor_failed = false;       ///< `sensorBad`; the original never sets it
    Required<bool> heating_enabled;   ///< false: only frost protection may ask for heat
    Required<bool> heat_pump_likely;  ///< `hpLikely`, spec 04b
};

}  // namespace ot3::hybrid
