// Every setting arrives in the field that belongs to it. The fields have defaults, so the compiler does
// not notice one that is forgotten: the unit would then use the default instead of what the user has chosen.
#include "settings_mapping.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <tuple>
#include <utility>

#include "ot3/control_settings.h"
#include "ot3/display/dimming.h"
#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_settings.h"
#include "ot3/sensors_ble_packet.h"
#include "ot3/settings.h"

namespace {

using namespace std::string_view_literals;
using namespace ot3;
using settings::Id;
using settings::Settings;
using settings::Value;

// The fields of each struct in their order. A new field does not compile here until it has a name, and then it needs a
// value in the test below.

/// Without `left_out`, which is no setting but depends on the kind of start.
auto fields_of(const control::HeatingSettings& heating) {
    const auto& [mode, algorithm, room_setpoint, pid, band, ch_min, ch_max, pid_floor, manual_setpoint, on_failure,
                 failure_setpoint, filter_factor, burner_protection] = heating;
    const auto& [kp, ki] = pid;
    const auto& [top, bottom, curve_offset, curve_slope] = band;
    const auto& [level, rest_minutes, limit, left_out] = burner_protection;
    return std::tuple(mode, algorithm, room_setpoint, kp, ki, top, bottom, curve_offset, curve_slope, ch_min, ch_max,
                      pid_floor, manual_setpoint, on_failure, failure_setpoint, filter_factor, level, rest_minutes,
                      limit);
}

/// Without `sources_left_out`, which is no setting but depends on the kind of start.
auto fields_of(const control::SensorSettings& sensors) {
    const auto& [room_source, ble_address, outside_source, room_offset, outside_offset, feels_like, incomplete,
                 fallback, sources_left_out, fault_threshold, fault_count] = sensors;
    return std::tuple(room_source, ble_address, outside_source, room_offset, outside_offset, feels_like, incomplete,
                      fallback, fault_threshold, fault_count);
}

auto fields_of(const control::HotWaterSettings& hot_water) {
    const auto& [enabled, setpoint, legionella_boost, legionella_weekday] = hot_water;
    return std::tuple(enabled, setpoint, legionella_boost, legionella_weekday);
}

auto fields_of(const control::BoilerSettings& boiler) {
    const auto& [master_id, max_modulation, repeat_max_modulation, finds_exhaust_format] = boiler;
    return std::tuple(master_id, max_modulation, repeat_max_modulation, finds_exhaust_format);
}

/// Without the highest flow setpoint, which HybridPart::prepare() fills in.
auto fields_of(const hybrid::Settings& hybrid) {
    const auto& [flow_at_design, emitter_exponent, outside_filter, building_time, trim_limit, trim_gain, fallback_kp,
                 fallback_ki, min_burn, min_off, max_cycles, release, ramp, condensing_return, heating_limit,
                 emitter_cap, boiler_floor, quick_setback, frost_protection, frost_room, pulse, adapt_curve,
                 open_window, appliance, ch_max, emitter_base] = hybrid;
    return std::tuple(flow_at_design, emitter_exponent, outside_filter, building_time, trim_limit, trim_gain,
                      fallback_kp, fallback_ki, min_burn, min_off, max_cycles, release, ramp, condensing_return,
                      heating_limit, emitter_cap, boiler_floor, quick_setback, frost_protection, frost_room, pulse,
                      adapt_curve, open_window, appliance, emitter_base);
}

/// Without the integral of the trim, which has its own place (KeptIntegral).
auto fields_of(const hybrid::LearnedValues& learned) {
    const auto& [design_flow, trim_integral, steady_flow, lowest_flow, demand_hours] = learned;
    return std::tuple(design_flow, steady_flow, lowest_flow, demand_hours);
}

/// Without the preview, which is no setting.
auto fields_of(const display::LightSettings& light) {
    const auto& [active_brightness, dimmed_brightness, dim_after, off_after, previews_dimmed] = light;
    return std::tuple(active_brightness, dimmed_brightness, dim_after, off_after);
}

/// `wanted`: one value for each field, none of them its default.
template <typename Struct, typename... Wanted>
void check_fields(const Struct& filled, const Wanted&... wanted) {
    const auto actual = fields_of(filled);
    const auto defaults = fields_of(Struct{});
    static_assert(std::tuple_size_v<decltype(actual)> == sizeof...(wanted));
    const std::tuple values(wanted...);
    const auto check_one = [&]<std::size_t kIndex>() {
        INFO("field ", kIndex);
        CHECK(std::get<kIndex>(actual) == std::get<kIndex>(values));
        CHECK(std::get<kIndex>(defaults) != std::get<kIndex>(values));
    };
    [&]<std::size_t... kIndices>(std::index_sequence<kIndices...>) {
        (check_one.template operator()<kIndices>(), ...);
    }(std::index_sequence_for<Wanted...>());
}

void set_all(Settings& settings, std::initializer_list<std::pair<Id, Value>> values) {
    for (const auto& [id, value] : values) {
        REQUIRE(settings.set(id, value));
    }
}

}  // namespace

TEST_CASE("every setting of the heating arrives in its field") {
    Settings settings;
    set_all(settings, {{Id::ChMode, "manual"sv},
                       {Id::HeatingAlgo, std::uint8_t{3}},
                       {Id::RoomSp, 19.5F},
                       {Id::PidKp, 17.0F},
                       {Id::PidKi, 0.02F},
                       {Id::HysteresisTop, 0.25F},
                       {Id::HysteresisBot, -0.35F},
                       {Id::CurveOffset, 48.0F},
                       {Id::CurveSlope, -0.9F},
                       {Id::ChMin, 31.0F},
                       {Id::ChLimit, 62.0F},
                       {Id::PidFloor, 38.0F},
                       {Id::ManualSetpoint, 44.0F},
                       {Id::HeatSensFail, true},
                       {Id::SensorFailSp, 41.0F},
                       {Id::RoomTempFilter, 0.5F},
                       {Id::BurnerProt, std::uint8_t{2}},
                       {Id::BpRest, std::uint8_t{12}},
                       {Id::BpLimit, 0.4F}});
    check_fields(ot3::app::control_settings(settings).heating, control::HeatingMode::Manual, control::Algorithm::Hybrid,
                 19.5F, 17.0F, 0.02F, 0.25F, -0.35F, 48.0F, -0.9F, 31.0F, 62.0F, 38.0F, 44.0F, true, 41.0F, 0.5F, 2, 12,
                 0.4F);
}

TEST_CASE("a reduced start takes the network's sensors and burner protection away, and nothing else (decision 68)") {
    Settings settings;
    set_all(settings, {{Id::ChMode, "manual"sv},
                       {Id::RoomSp, 19.5F},
                       {Id::TempSource, std::int32_t{2}},
                       {Id::BurnerProt, std::uint8_t{2}},
                       {Id::BpRest, std::uint8_t{12}},
                       {Id::BpLimit, 0.4F}});
    const control::ControlSettings stored = ot3::app::control_settings(settings);
    const control::ControlSettings normal = ot3::app::control_settings_for(settings, false);
    CHECK(fields_of(normal.heating) == fields_of(stored.heating));
    CHECK_FALSE(normal.sensors.network_sources_left_out);
    CHECK_FALSE(normal.heating.burner_protection.left_out);

    control::ControlSettings reduced = ot3::app::control_settings_for(settings, true);
    CHECK(reduced.sensors.network_sources_left_out);
    CHECK(reduced.heating.burner_protection.left_out);
    CHECK(reduced.heating.burner_protection.level == 0);
    reduced.heating.burner_protection = stored.heating.burner_protection;
    CHECK(fields_of(reduced.heating) == fields_of(stored.heating));
    CHECK(fields_of(reduced.sensors) == fields_of(stored.sensors));
}

TEST_CASE("every setting of the sensors arrives in its field") {
    constexpr std::string_view kAddress = "A4:C1:38:01:02:03";
    Settings settings;
    set_all(settings, {{Id::TempSource, std::int32_t{2}},
                       {Id::BleSensorAddr, kAddress},
                       {Id::OutTempSrc, std::uint8_t{5}},
                       {Id::IntSensOffs, std::uint8_t{0xF6}},
                       {Id::ExtSensOffs, std::uint8_t{12}},
                       {Id::UsePerceivTemp, true},
                       {Id::SensorFallback, true},
                       {Id::OwFaultThrsh, 2.5F},
                       {Id::OwFaultCntIgn, std::int32_t{7}}});
    check_fields(ot3::app::control_settings(settings).sensors, control::RoomSource::Ble,
                 sensors::usable_address(kAddress), control::OutsideSource::OpenWeatherMap, std::int8_t{-10},
                 std::int8_t{12}, true, true, true, 2.5F, std::uint8_t{7});
}

TEST_CASE("every setting of hot water and boiler arrives in its field") {
    Settings settings;
    set_all(settings, {{Id::DhwMode, "off"sv},
                       {Id::DhwSp, 47.0F},
                       {Id::LegionellaEn, true},
                       {Id::LegionellaDay, std::int32_t{4}},
                       {Id::MemberId, std::int32_t{11}},
                       {Id::ModLevel, std::int32_t{35}},
                       {Id::LoopMaxModLvl, true},
                       {Id::ExhaustOther, true}});
    const control::ControlSettings control = ot3::app::control_settings(settings);
    check_fields(control.hot_water, false, 47.0F, true, std::uint8_t{4});
    check_fields(control.boiler, std::uint8_t{11}, std::uint8_t{35}, true, true);
}

TEST_CASE("every setting of Hybrid arrives in its field") {
    constexpr float kEmitterCapC = 35.0F;
    Settings settings;
    set_all(settings, {{Id::FlowAtDesign, 58.0F},
                       {Id::EmitExp, 1.1F},
                       {Id::OutFilterH, 3.0F},
                       {Id::BldTimeConstH, 40.0F},
                       {Id::TrimAuth, 7.0F},
                       {Id::KpBase, 3.5F},
                       {Id::PidKp, 17.0F},
                       {Id::PidKi, 0.02F},
                       {Id::MinBurnSec, std::int32_t{240}},
                       {Id::MinOffSec, std::int32_t{420}},
                       {Id::MaxCyclesH, std::int32_t{5}},
                       {Id::DmRelease, 45.0F},
                       {Id::RampLimit, 1.2F},
                       {Id::CondTarget, 50.0F},
                       {Id::HeatLimitD, 4.0F},
                       {Id::EmitterCap, kEmitterCapC},
                       {Id::BoilerFloor, 28.0F},
                       {Id::QuickSetback, false},
                       {Id::FrostProt, false},
                       {Id::FrostTemp, 8.0F},
                       {Id::PwmLowLoad, false},
                       {Id::AdaptCurve, false},
                       {Id::OpenWindowEn, false},
                       {Id::ApplType, std::uint8_t{2}}});
    check_fields(ot3::app::hybrid_settings(settings), 58.0F, 1.1F, 3.0F, 40.0F, 7.0F, 3.5F, 17.0F, 0.02F,
                 std::uint16_t{240}, std::uint16_t{420}, std::uint8_t{5}, 45.0F, 1.2F, 50.0F, 4.0F, kEmitterCapC, 28.0F,
                 false, false, 8.0F, false, false, false, hybrid::Appliance::HeatPump,
                 hybrid::emitter_base(kEmitterCapC));
}

TEST_CASE("everything that Hybrid has learned arrives in its field") {
    Settings settings;
    set_all(settings,
            {{Id::LearnFad, 57.0F}, {Id::LearnTflow, 43.0F}, {Id::LearnOpv, 39.0F}, {Id::LearnDemandH, 60.0F}});
    check_fields(ot3::app::learned_values(settings), 57.0F, 43.0F, 39.0F, 60.0F);
}

TEST_CASE("every setting of the brightness arrives in its field") {
    Settings settings;
    set_all(settings, {{Id::DispActBright, std::uint8_t{201}},
                       {Id::DispDimBright, std::uint8_t{52}},
                       {Id::DispDimTout, std::uint8_t{13}},
                       {Id::DispOffTout, std::uint8_t{24}}});
    check_fields(ot3::app::light_settings(settings), std::uint8_t{201}, std::uint8_t{52}, std::uint8_t{13},
                 std::uint8_t{24});
}
