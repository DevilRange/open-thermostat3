#pragma once

#include <fuzzer/FuzzedDataProvider.h>

#include <array>
#include <bit>
#include <cstdint>

#include "ot3/control_settings.h"
#include "ot3/deviations.h"

/// Switches and settings for the fuzz targets, possible ones and others.
namespace ot3::test {

/// Any bits, so also infinity, NaN and denormal numbers; or something usual.
inline float any_float(FuzzedDataProvider& input) {
    if (input.ConsumeBool()) {
        return std::bit_cast<float>(input.ConsumeIntegral<std::uint32_t>());
    }
    return static_cast<float>(input.ConsumeIntegralInRange<int>(-500, 1500)) / 10.0F;
}

inline Deviations some_deviations(FuzzedDataProvider& input) {
    std::array<bool, sizeof(Deviations)> switches{};
    for (bool& one : switches) {
        one = input.ConsumeBool();
    }
    return std::bit_cast<Deviations>(switches);
}

inline void change_heating(FuzzedDataProvider& input, control::HeatingSettings& heating) {
    heating.mode = static_cast<control::HeatingMode>(input.ConsumeIntegralInRange<int>(0, 5));
    heating.algorithm = static_cast<control::Algorithm>(input.ConsumeIntegral<std::uint8_t>());
    heating.room_setpoint_c = any_float(input);
    heating.pid = {.kp = any_float(input), .ki = any_float(input)};
    heating.band = {.top_k = any_float(input),
                    .bottom_k = any_float(input),
                    .curve_offset_c = any_float(input),
                    .curve_slope = any_float(input)};
    heating.ch_min_c = any_float(input);
    heating.ch_max_c = any_float(input);
    heating.pid_floor_c = any_float(input);
    heating.burner_protection = {.level = input.ConsumeIntegralInRange<std::uint8_t>(0, 4),
                                 .rest_minutes = input.ConsumeIntegral<std::uint8_t>(),
                                 .limit_k = any_float(input)};
    heating.manual_setpoint_c = any_float(input);
    heating.heat_on_sensor_failure = input.ConsumeBool();
    heating.sensor_failure_setpoint_c = any_float(input);
    heating.room_filter_factor =
        input.ConsumeBool() ? input.ConsumeFloatingPointInRange<float>(0.0001F, 1.0F) : any_float(input);
}

inline void change_sensors(FuzzedDataProvider& input, control::SensorSettings& sensors) {
    sensors.room_source = static_cast<control::RoomSource>(input.ConsumeIntegralInRange<int>(0, 5));
    sensors.outside_source = static_cast<control::OutsideSource>(input.ConsumeIntegralInRange<int>(0, 8));
    sensors.room_offset_steps = input.ConsumeIntegral<std::int8_t>();
    sensors.outside_offset_steps = input.ConsumeIntegral<std::int8_t>();
    sensors.use_feels_like = input.ConsumeBool();
    sensors.fault_change_threshold_k = any_float(input);
    sensors.fault_count_ignore = input.ConsumeIntegral<std::uint8_t>();
}

inline void change_hot_water(FuzzedDataProvider& input, control::HotWaterSettings& hot_water) {
    hot_water.enabled = input.ConsumeBool();
    hot_water.setpoint_c = any_float(input);
    hot_water.legionella_boost = input.ConsumeBool();
    hot_water.legionella_weekday = input.ConsumeIntegral<std::uint8_t>();
}

}  // namespace ot3::test
