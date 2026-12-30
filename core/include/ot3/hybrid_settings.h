#pragma once

#include <cstdint>

namespace ot3::hybrid {

/// Setting `applType`.
enum class Appliance : std::uint8_t { CondensingGas = 0, OtherBoiler = 1, HeatPump = 2, HybridHeatPump = 3 };

/// Defaults of spec 04, 2.2.
namespace defaults {
inline constexpr float kFlowAtDesignC = 55.0F;
inline constexpr float kEmitterExponent = 1.25F;
inline constexpr float kOutsideFilterH = 2.0F;
inline constexpr float kBuildingTimeConstantH = 25.0F;
inline constexpr float kTrimLimitK = 8.0F;
inline constexpr float kTrimGain = 2.5F;
inline constexpr float kFallbackKp = 30.0F;
inline constexpr float kFallbackKi = 0.01F;
inline constexpr std::uint16_t kMinBurnS = 180;
inline constexpr std::uint16_t kMinOffS = 300;
inline constexpr std::uint8_t kMaxCyclesPerH = 6;
inline constexpr float kReleaseDegreeMinutes = 30.0F;
inline constexpr float kRampKPerMin = 1.5F;
inline constexpr float kCondensingReturnC = 52.0F;
inline constexpr float kHeatingLimitK = 3.0F;
inline constexpr float kFrostRoomC = 6.0F;
inline constexpr float kChMaxC = 80.0F;
inline constexpr float kEmitterBaseC = 27.0F;
}  // namespace defaults

/// Settings (spec 04, 2.2, which has the storage keys, units and ranges). They are used as they
/// are: any finite number is allowed, as in the original, and must not cause undefined behaviour.
struct Settings {
    float flow_at_design_c = defaults::kFlowAtDesignC;    ///< `flowAtDesign`: flow temperature at -10 degC outside
    float emitter_exponent = defaults::kEmitterExponent;  ///< `emitExp`
    float outside_filter_h = defaults::kOutsideFilterH;   ///< `outFilterH`
    float building_time_constant_h = defaults::kBuildingTimeConstantH;  ///< `bldTimeConstH`
    float trim_limit_k = defaults::kTrimLimitK;                         ///< `trimAuth`
    float trim_gain = defaults::kTrimGain;                              ///< `kpBase`
    float fallback_kp = defaults::kFallbackKp;                          ///< `pidKp`
    float fallback_ki = defaults::kFallbackKi;                          ///< `pidKi`
    std::uint16_t min_burn_s = defaults::kMinBurnS;                     ///< `minBurnSec`
    std::uint16_t min_off_s = defaults::kMinOffS;                       ///< `minOffSec`
    std::uint8_t max_cycles_per_h = defaults::kMaxCyclesPerH;           ///< `maxCyclesH`
    float release_degree_minutes = defaults::kReleaseDegreeMinutes;     ///< `dmRelease`
    float ramp_k_per_min = defaults::kRampKPerMin;                      ///< `rampLimit`
    float condensing_return_c = defaults::kCondensingReturnC;           ///< `condTarget`, 0 = off
    float heating_limit_k = defaults::kHeatingLimitK;                   ///< `heatLimitD`, 0 = off
    float emitter_cap_c = 0.0F;                                         ///< `emitterCap`, 0 = none
    float boiler_floor_c = 0.0F;                                        ///< `boilerFloor`, 0 = none
    bool quick_setback = true;                                          ///< `quickSetback`
    bool frost_protection = true;                                       ///< `frostProt`
    float frost_room_c = defaults::kFrostRoomC;                         ///< `frostTemp`
    bool pulse_at_low_load = true;                                      ///< `pwmLowLoad`
    bool adapt_curve = true;                                            ///< `adaptCurve`
    bool detect_open_window = true;  ///< `openWindowEn`, docs/features/F06; the original has no such setting
    Appliance appliance = Appliance::CondensingGas;
    float ch_max_c = defaults::kChMaxC;              ///< effective CH maximum of spec 01
    float emitter_base_c = defaults::kEmitterBaseC;  ///< see `emitter_base`
};

/// Flow temperature at which the emitters give no useful heat, for `Settings::emitter_base_c`: lower for a floor
/// heating, which shows by its cap.
[[nodiscard]] float emitter_base(float emitter_cap_c);

}  // namespace ot3::hybrid
