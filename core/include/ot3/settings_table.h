#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <variant>

/// All settings with name, type and default (spec 03a, 4.4). Names, types and the order are those of the original: the
/// names are the keys in the flash storage and in the backup file, the order is that of the backup file. Our own
/// settings stand at the end.
namespace ot3::settings {

enum class Id : std::uint8_t {
    SleepDisable,
    OtPrint,
    HeatSensFail,
    LoopMaxModLvl,
    TelemetryEn,
    UsePerceivTemp,
    HaStatePeriod,
    OtMqttOut,
    HeatingAlgo,
    OutTempSrc,
    DispActBright,
    DispDimBright,
    DispDimTout,
    DispOffTout,
    RoomSpMin,
    RoomSpMax,
    IntSensOffs,
    ExtSensOffs,
    OwFaultThrsh,
    OwFaultCntIgn,
    TempSource,
    MqttPort,
    MqttTimeout,
    ChLimit,
    ChMin,
    ManualSetpoint,
    RoomTempFilter,
    PidKi,
    PidKp,
    RoomSp,
    DhwSp,
    SensorFailSp,
    LocationLat,
    LocationLng,
    HysteresisTop,
    HysteresisBot,
    CurveOffset,
    CurveSlope,
    RoomSpStep,
    ChMode,
    DhwMode,
    BleSensorAddr,
    MqttIp,
    MqttUser,
    MqttPass,
    WeatherApi,
    OpenWeatherApi,
    MqttUseTls,
    MqttIdTopics,
    OtaMark,
    TzId,
    Tz,
    ScheduleEn,
    Schedule,
    MemberId,
    ModLevel,
    RemoteJwt,
    RemoteBrkUri,
    RemoteUser,
    RemotePass,
    RmtTopicPfx,
    WebAuthEn,
    WebAuthHash,
    SntpSrv1,
    SntpSrv2,
    SntpSrv3,
    ApplType,
    FlowAtDesign,
    EmitExp,
    TrimAuth,
    KpBase,
    MinBurnSec,
    MinOffSec,
    MaxCyclesH,
    DmRelease,
    RampLimit,
    CondTarget,
    HeatLimitD,
    QuickSetback,
    FrostProt,
    FrostTemp,
    OutFilterH,
    BldTimeConstH,
    EmitterCap,
    BoilerFloor,
    PwmLowLoad,
    PwmId14Zero,
    AdaptCurve,
    OptStart,
    MaxPreheatMin,
    LegionellaEn,
    LegionellaDay,
    LearnFad,
    LearnM0,
    LearnTflow,
    LearnOpv,
    LearnDemandH,
    CapUnsup,
    CapQuar,
    CapKey,
    OpenWindowEn,
    BoostDelta,
    BoostMinutes,
    PidFloor,
    SensorFallback,
    ExhaustOther,
    BurnerProt,
    BpRest,
    BpLimit,
};

/// The value of a setting. The order of the types is that of `Type`.
using Value = std::variant<bool, std::uint8_t, std::int32_t, float, std::string_view>;
enum class Type : std::uint8_t { Flag, Byte, Whole, Number, Text };

struct Row {
    Id id{};
    std::string_view key;
    Value standard;
};

inline constexpr auto kTable = std::to_array<Row>({
    {Id::SleepDisable, "sleepDisable", false},
    {Id::OtPrint, "otPrint", false},
    {Id::HeatSensFail, "heatSensFail", false},
    {Id::LoopMaxModLvl, "loopMaxModLvl", true},
    {Id::TelemetryEn, "telemetryEn", true},
    {Id::UsePerceivTemp, "usePerceivTemp", false},
    {Id::HaStatePeriod, "HaStatePeriod", std::uint8_t{5}},
    {Id::OtMqttOut, "OtMqttOut", std::uint8_t{0}},
    {Id::HeatingAlgo, "HeatingAlgo", std::uint8_t{0}},
    {Id::OutTempSrc, "OutTempSrc", std::uint8_t{6}},
    {Id::DispActBright, "DispActBright", std::uint8_t{255}},
    {Id::DispDimBright, "DispDimBright", std::uint8_t{150}},
    {Id::DispDimTout, "DispDimTout", std::uint8_t{30}},
    {Id::DispOffTout, "DispOffTout", std::uint8_t{60}},
    {Id::RoomSpMin, "RoomSpMin", std::uint8_t{5}},
    {Id::RoomSpMax, "RoomSpMax", std::uint8_t{30}},
    {Id::IntSensOffs, "IntSensOffs", std::uint8_t{0}},
    {Id::ExtSensOffs, "ExtSensOffs", std::uint8_t{0}},
    {Id::OwFaultThrsh, "OwFaultThrsh", 1.5F},
    {Id::OwFaultCntIgn, "OwFaultCntIgn", 3},
    {Id::TempSource, "tempSource", 0},
    {Id::MqttPort, "mqttPort", 1883},
    {Id::MqttTimeout, "mqttTimeout", 200},
    {Id::ChLimit, "chLimit", 0.0F},
    {Id::ChMin, "chMin", 0.0F},
    {Id::ManualSetpoint, "manualSetpoint", 50.0F},
    {Id::RoomTempFilter, "roomTempFilter", 0.00833F},
    {Id::PidKi, "pidKi", 0.01F},
    {Id::PidKp, "pidKp", 30.0F},
    {Id::RoomSp, "roomSp", 21.0F},
    {Id::DhwSp, "dhwSp", 60.0F},
    {Id::SensorFailSp, "sensorFailSp", 45.0F},
    {Id::LocationLat, "locationLat", 0.0F},
    {Id::LocationLng, "locationLng", 0.0F},
    {Id::HysteresisTop, "HysteresisTop", 0.15F},
    {Id::HysteresisBot, "HysteresisBot", -0.15F},
    {Id::CurveOffset, "CurveOffset", 54.0F},
    {Id::CurveSlope, "CurveSlope", -1.2F},
    {Id::RoomSpStep, "RoomSpStep", 0.5F},
    {Id::ChMode, "chMode", "off"},
    {Id::DhwMode, "dhwMode", "water"},
    {Id::BleSensorAddr, "bleSensorAddr", ""},
    {Id::MqttIp, "mqttIp", ""},
    {Id::MqttUser, "mqttUser", ""},
    {Id::MqttPass, "mqttPass", ""},
    {Id::WeatherApi, "weatherApi", ""},
    {Id::OpenWeatherApi, "openWeatherApi", ""},
    {Id::MqttUseTls, "mqttUseTls", false},
    {Id::MqttIdTopics, "mqttIdTopics", true},
    {Id::OtaMark, "OtaMark", ""},
    {Id::TzId, "tzId", 353},
    {Id::Tz, "tz", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {Id::ScheduleEn, "scheduleEn", false},
    {Id::Schedule, "schedule", "{}"},
    {Id::MemberId, "memberId", 255},
    {Id::ModLevel, "modLevel", 100},
    {Id::RemoteJwt, "remoteJwt", ""},
    {Id::RemoteBrkUri, "remoteBrkUri", ""},
    {Id::RemoteUser, "remoteUser", ""},
    {Id::RemotePass, "remotePass", ""},
    {Id::RmtTopicPfx, "rmtTopicPfx", ""},
    {Id::WebAuthEn, "webAuthEn", false},
    {Id::WebAuthHash, "webAuthHash", ""},
    {Id::SntpSrv1, "sntpSrv1", ""},
    {Id::SntpSrv2, "sntpSrv2", ""},
    {Id::SntpSrv3, "sntpSrv3", ""},
    {Id::ApplType, "applType", std::uint8_t{0}},
    {Id::FlowAtDesign, "flowAtDesign", 55.0F},
    {Id::EmitExp, "emitExp", 1.25F},
    {Id::TrimAuth, "trimAuth", 8.0F},
    {Id::KpBase, "kpBase", 2.5F},
    {Id::MinBurnSec, "minBurnSec", 180},
    {Id::MinOffSec, "minOffSec", 300},
    {Id::MaxCyclesH, "maxCyclesH", 6},
    {Id::DmRelease, "dmRelease", 30.0F},
    {Id::RampLimit, "rampLimit", 1.5F},
    {Id::CondTarget, "condTarget", 52.0F},
    {Id::HeatLimitD, "heatLimitD", 3.0F},
    {Id::QuickSetback, "quickSetback", true},
    {Id::FrostProt, "frostProt", true},
    {Id::FrostTemp, "frostTemp", 6.0F},
    {Id::OutFilterH, "outFilterH", 2.0F},
    {Id::BldTimeConstH, "bldTimeConstH", 25.0F},
    {Id::EmitterCap, "emitterCap", 0.0F},
    {Id::BoilerFloor, "boilerFloor", 0.0F},
    {Id::PwmLowLoad, "pwmLowLoad", true},
    {Id::PwmId14Zero, "pwmId14Zero", false},
    {Id::AdaptCurve, "adaptCurve", true},
    {Id::OptStart, "optStart", true},
    {Id::MaxPreheatMin, "maxPreheatMin", 180},
    {Id::LegionellaEn, "legionellaEn", false},
    {Id::LegionellaDay, "legionellaDay", 0},
    {Id::LearnFad, "learnFad", 0.0F},
    {Id::LearnM0, "learnM0", 30.0F},
    {Id::LearnTflow, "learnTflow", 0.0F},
    {Id::LearnOpv, "learnOpv", 0.0F},
    {Id::LearnDemandH, "learnDemandH", 0.0F},
    {Id::CapUnsup, "capUnsup", 0},
    {Id::CapQuar, "capQuar", 0},
    {Id::CapKey, "capKey", 0},
    // Not in the original, which skips unknown keys of a backup:
    {Id::OpenWindowEn, "openWindowEn", true},
    {Id::BoostDelta, "boostDelta", 2.0F},
    {Id::BoostMinutes, "boostMinutes", 60},
    {Id::PidFloor, "pidFloor", 0.0F},
    {Id::SensorFallback, "sensorFallback", false},
    {Id::ExhaustOther, "exhaustOther", false},
    {Id::BurnerProt, "burnerProt", std::uint8_t{0}},
    {Id::BpRest, "bpRest", std::uint8_t{0}},
    {Id::BpLimit, "bpLimit", 0.0F},
});
inline constexpr std::size_t kCount = kTable.size();

[[nodiscard]] constexpr std::size_t index_of(Id id) {
    return static_cast<std::size_t>(id);
}
/// True for the settings that the original does not have.
[[nodiscard]] constexpr bool is_ours(Id id) {
    return index_of(id) >= index_of(Id::OpenWindowEn);
}
/// True for what the firmware learns. The value in use is ahead of the setting for up to an hour.
[[nodiscard]] constexpr bool is_learned(Id id) {
    return id == Id::LearnFad || id == Id::LearnM0 || id == Id::LearnTflow || id == Id::LearnOpv ||
           id == Id::LearnDemandH;
}
[[nodiscard]] constexpr const Row& row_of(Id id) {
    return std::span(kTable)[index_of(id)];
}
[[nodiscard]] constexpr Type type_of(Id id) {
    return static_cast<Type>(row_of(id).standard.index());
}

/// The C++ type of a setting.
template <Id kId>
using ValueOf = std::variant_alternative_t<row_of(kId).standard.index(), Value>;

/// The setting with this storage key.
[[nodiscard]] std::optional<Id> find_key(std::string_view key);

}  // namespace ot3::settings
