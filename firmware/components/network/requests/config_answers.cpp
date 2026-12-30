#include <array>

#include "ot3/room_source_names.h"
#include "ot3/settings_table.h"
#include "own_settings.h"
#include "password.h"
#include "shown_setting.h"
#include "state_answers.h"

namespace ot3::network {

namespace {

using settings::Id;

// The order of the original.
constexpr auto kBeforeIntegral = std::to_array<ShownSetting>({
    {"chMax", Id::ChLimit},
    {"chMin", Id::ChMin},
    {"roomSpStep", Id::RoomSpStep},
    {"roomSpMin", Id::RoomSpMin},
    {"roomSpMax", Id::RoomSpMax},
    {"intSensorOffset", Id::IntSensOffs, Shown::OffsetInK},
    {"extSensorOffset", Id::ExtSensOffs, Shown::OffsetInK},
    {"sensorFaultChangeThreshold", Id::OwFaultThrsh},
    {"sensorFaultCountIgnore", Id::OwFaultCntIgn},
    {"heatOnSensorFail", Id::HeatSensFail},
    {"mqttAddress", Id::MqttIp},
    {"mqttConnectionTimeout", Id::MqttTimeout},
    {"mqttHasPassword", Id::MqttPass, Shown::WhetherFilled},
    {"mqttHaStatePeriod", Id::HaStatePeriod},
    {"mqttUseUniqueTopics", Id::MqttIdTopics},
    {"mqttPort", Id::MqttPort},
    {"mqttUser", Id::MqttUser},
    {"mqttUseTls", Id::MqttUseTls},
    {"otSerialOut", Id::OtPrint},
});
constexpr auto kBeforeFloor = std::to_array<ShownSetting>({
    {"pidKi", Id::PidKi},
    {"pidKp", Id::PidKp},
});
constexpr auto kAfterFloor = std::to_array<ShownSetting>({
    {"sensorFailureSp", Id::SensorFailSp},
    {"telemetryEn", Id::TelemetryEn},
    {"otMqttPub", Id::OtMqttOut},
    {"dispActBrightness", Id::DispActBright},
    {"dispDimBrightness", Id::DispDimBright},
    {"dispDimTimeout", Id::DispDimTout},
    {"dispOffTimeout", Id::DispOffTout},
    {"heatingAlgorithm", Id::HeatingAlgo},
    {"hysteresisTop", Id::HysteresisTop},
    {"hysteresisBot", Id::HysteresisBot},
    {"curveOffset", Id::CurveOffset},
    {"curveSlope", Id::CurveSlope},
    {"outsideSource", Id::OutTempSrc},
    {"locationLat", Id::LocationLat},
    {"locationLng", Id::LocationLng},
    {"weatherApiKey", Id::WeatherApi},
    {"openWeatherMapApiKey", Id::OpenWeatherApi},
    {"useFeelsLikeTemp", Id::UsePerceivTemp},
});
constexpr auto kBeforePassword = std::to_array<ShownSetting>({
    {"remoteBrokerUri", Id::RemoteBrkUri},
    {"remoteTopicPrefix", Id::RmtTopicPfx},
    {"remoteUser", Id::RemoteUser},
    {"remoteHasPassword", Id::RemotePass, Shown::WhetherFilled},
    {"sntpServer1", Id::SntpSrv1},
    {"sntpServer2", Id::SntpSrv2},
    {"sntpServer3", Id::SntpSrv3},
    {"webAuthEn", Id::WebAuthEn},
    {"boostDelta", Id::BoostDelta},  // ours (F07)
    {"boostMinutes", Id::BoostMinutes},
    {"sensorFallback", Id::SensorFallback},  // ours (F01)
    {"exhaustOther", Id::ExhaustOther},      // ours (F02)
    {"burnerProt", Id::BurnerProt},          // ours (F05)
    {"bpRest", Id::BpRest},
    {"bpLimit", Id::BpLimit},
});

}  // namespace

void write_config_state(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    for (const ShownSetting& field : kBeforeIntegral) {
        write_setting(json, settings, field);
    }
    json.number("pidIntegral", readings.integral);
    for (const ShownSetting& field : kBeforeFloor) {
        write_setting(json, settings, field);
    }
    write_pid_floor(json, settings, readings);  // ours (F10)
    for (const ShownSetting& field : kAfterFloor) {
        write_setting(json, settings, field);
    }
    json.text("mqttOutsideSensorTopic", readings.mqtt.outside_topic);
    for (const ShownSetting& field : kBeforePassword) {
        write_setting(json, settings, field);
    }
    json.flag("webAuthHasPass", read_password_hash(settings.get<Id::WebAuthHash>()).has_value());
    write_own_settings(json, settings, readings);
}

void write_schedule_state(JsonPrinter& json, const Settings& settings, const Readings& /*readings*/) {
    json.whole("enabled", settings.get<Id::ScheduleEn>() ? 1 : 0);
    json.whole("tz_id", settings.get<Id::TzId>());
    json.text("schedule", settings.get<Id::Schedule>());
}

void write_sensor_config_state(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    json.text("sensorMode", settings::room_source_name(settings));
    json.text("bleAddr", settings.get<Id::BleSensorAddr>());
    json.text("mqttSensorTopic", readings.mqtt.room_topic);
}

}  // namespace ot3::network
