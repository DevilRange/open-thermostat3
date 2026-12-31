#include <array>

#include "ot3/network/hybrid_texts.h"
#include "shown_setting.h"
#include "state_answers.h"

namespace ot3::network {

namespace {

using settings::Id;

constexpr auto kSettings = std::to_array<ShownSetting>({
    {"openWindowEn", Id::OpenWindowEn},  // ours (F06)
    {"optStart", Id::OptStart},
    {"maxPreheatMin", Id::MaxPreheatMin},
    {"legionellaEn", Id::LegionellaEn},
    {"legionellaDay", Id::LegionellaDay},
    {"heatingAlgorithm", Id::HeatingAlgo},
    {"applType", Id::ApplType},
    {"flowAtDesign", Id::FlowAtDesign},
    {"emitExp", Id::EmitExp},
    {"trimAuth", Id::TrimAuth},
    {"kpBase", Id::KpBase},
    {"minBurnSec", Id::MinBurnSec},
    {"minOffSec", Id::MinOffSec},
    {"maxCyclesH", Id::MaxCyclesH},
    {"dmRelease", Id::DmRelease},
    {"rampLimit", Id::RampLimit},
    {"condTarget", Id::CondTarget},
    {"heatLimitD", Id::HeatLimitD},
    {"quickSetback", Id::QuickSetback},
    {"frostProt", Id::FrostProt},
    {"frostTemp", Id::FrostTemp},
    {"outFilterH", Id::OutFilterH},
    {"bldTimeConstH", Id::BldTimeConstH},
    {"emitterCap", Id::EmitterCap},
    {"boilerFloor", Id::BoilerFloor},
    {"pwmLowLoad", Id::PwmLowLoad},
    {"adaptCurve", Id::AdaptCurve},
});

[[gnu::noinline]] void write_state_text(JsonPrinter& json, const hybrid::Result& result) {
    std::array<char, kLongestHybridText> buffer{};
    json.text("state", hybrid_state_text(result, buffer));
}

[[gnu::noinline]] void write_result(JsonPrinter& json, const hybrid::Result& result) {
    const hybrid::Decision& decision = result.decision;
    json.number("tset", hybrid::flow_setpoint(decision));
    json.number("tsetFF", result.curve_c);
    json.number("trim", result.trim_k);
    json.number("toutEff", result.outside_now_c);
    json.number("toutAtt", result.outside_mean_c);
    json.number("dm", decision.degree_minutes);
    json.number("dutyPct", decision.duty_percent);
    json.flag("ffAbsent", result.on_fallback);
    json.flag("heatLimited", decision.heating_limited);
    json.flag("coasting", decision.coasting);
    json.flag("condGuard", decision.condensing_guard);
    json.flag("openWindow", result.window_open);
    json.flag("reachAssist", result.reach_assist);
}

[[gnu::noinline]] void write_abilities(JsonPrinter& json, const link::CapabilityMap* map) {
    std::array<char, kLongestHybridText> buffer{};
    json.text("capMap", capability_text(map, buffer));
}

[[gnu::noinline]] void write_boiler(JsonPrinter& json, const Readings& readings) {
    const link::BoilerModel& boiler = readings.boiler.model;
    const HybridReadings& hybrid = readings.hybrid;
    json.flag("pwmId14Hold", hybrid.pulses_at_lowest_power);
    json.whole("capacityKw", boiler.capacity_kw);
    json.whole("minModPct", boiler.min_modulation_percent);
    write_abilities(json, hybrid.abilities);
    json.flag("hpLikely", hybrid.looks_like_heat_pump);
    json.flag("id14Honored", hybrid.modulation_limit_works);
    json.flag("calibrating", hybrid.calibrating);
    json.flag("dhwBoost", hybrid.hot_water_boost);
    json.whole_if_known("burnerStarts", link::told_burner_starts(boiler));
    json.whole_if_known("burnerHours", link::told_burner_hours(boiler));
}

[[gnu::noinline]] void write_figures(JsonPrinter& json, const HybridFigures& figures) {
    json.whole("kpiStarts24h", figures.starts);
    json.whole("kpiBurnMin24h", figures.burn_minutes);
    json.number("kpiMeanBurnSec", figures.mean_burn_s);
    json.number("kpiRmsErrK", figures.room_error_k);
    json.number("kpiTretBelowPct", figures.cool_return_percent);
}

}  // namespace

void write_hybrid_state(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    const bool is_selected = settings.get<Id::HeatingAlgo>() == static_cast<std::uint8_t>(control::Algorithm::Hybrid);
    json.flag("active", is_selected && settings.get<Id::ChMode>() != "manual");
    write_state_text(json, readings.hybrid.result);
    json.number("roomTemp", readings.room_sensor.temperature_c);
    json.number("roomSetpoint", settings.get<Id::RoomSp>());
    write_result(json, readings.hybrid.result);
    write_boiler(json, readings);
    write_figures(json, readings.hybrid.figures);
    for (const ShownSetting& field : kSettings) {
        write_setting(json, settings, field);
    }
}

}  // namespace ot3::network
