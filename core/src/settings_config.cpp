#include "ot3/settings_config.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

#include "ot3/json_text.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_effects.h"

namespace ot3::settings {

namespace {

constexpr float kLowestFlowC = 10.0F;      // a CH min below it means "none" (spec 03a, 4.6)
constexpr float kOffsetStepsPerK = 20.0F;  // the offsets of the sensors are stored in steps of 0.05 K

enum class Rule : std::uint8_t {
    Any,           ///< every value of the right type
    NotZero,       ///< 0 is ignored
    NotEmpty,      ///< an empty text is ignored
    Range,         ///< outside of range_of() it is ignored
    RoomLimit,     ///< the same, and the fraction is cut off
    SensorOffset,  ///< -6.3 to 6.3 K, others are ignored; stored in steps
};

struct Field {
    const char* name = nullptr;
    Id id{};
    Rule rule = Rule::Any;
};

/// All fields that belong to one setting and have no effect on another one.
constexpr std::array kFields = {
    Field{"heatingAlgorithm", Id::HeatingAlgo},
    Field{"pidKp", Id::PidKp},
    Field{"pidKi", Id::PidKi},
    Field{"pidFloor", Id::PidFloor, Rule::Range},
    Field{"hysteresisTop", Id::HysteresisTop},
    Field{"hysteresisBot", Id::HysteresisBot},
    Field{"curveOffset", Id::CurveOffset},
    Field{"curveSlope", Id::CurveSlope},
    Field{"heatOnSensorFailure", Id::HeatSensFail},
    Field{"sensorFailureSp", Id::SensorFailSp, Rule::NotZero},
    Field{"roomSpStep", Id::RoomSpStep, Rule::Range},
    Field{"roomSpMin", Id::RoomSpMin, Rule::RoomLimit},
    Field{"roomSpMax", Id::RoomSpMax, Rule::RoomLimit},
    Field{"applType", Id::ApplType},
    Field{"flowAtDesign", Id::FlowAtDesign},
    Field{"emitExp", Id::EmitExp},
    Field{"trimAuth", Id::TrimAuth},
    Field{"kpBase", Id::KpBase},
    Field{"minBurnSec", Id::MinBurnSec},
    Field{"minOffSec", Id::MinOffSec},
    Field{"maxCyclesH", Id::MaxCyclesH},
    Field{"dmRelease", Id::DmRelease},
    Field{"rampLimit", Id::RampLimit},
    Field{"openWindowEn", Id::OpenWindowEn},
    Field{"sensorFallback", Id::SensorFallback},
    Field{"exhaustOther", Id::ExhaustOther},
    Field{"burnerProt", Id::BurnerProt, Rule::Range},
    Field{"bpRest", Id::BpRest, Rule::Range},
    Field{"bpLimit", Id::BpLimit, Rule::Range},
    Field{"boostDelta", Id::BoostDelta, Rule::Range},
    Field{"boostMinutes", Id::BoostMinutes, Rule::Range},
    Field{"condTarget", Id::CondTarget},
    Field{"heatLimitD", Id::HeatLimitD},
    Field{"quickSetback", Id::QuickSetback},
    Field{"frostProt", Id::FrostProt},
    Field{"frostTemp", Id::FrostTemp},
    Field{"outFilterH", Id::OutFilterH},
    Field{"bldTimeConstH", Id::BldTimeConstH},
    Field{"emitterCap", Id::EmitterCap},
    Field{"boilerFloor", Id::BoilerFloor},
    Field{"pwmLowLoad", Id::PwmLowLoad},
    Field{"adaptCurve", Id::AdaptCurve},
    Field{"optStart", Id::OptStart},
    Field{"maxPreheatMin", Id::MaxPreheatMin},
    Field{"legionellaEn", Id::LegionellaEn},
    Field{"legionellaDay", Id::LegionellaDay},
    Field{"intSensorOffset", Id::IntSensOffs, Rule::SensorOffset},
    Field{"extSensorOffset", Id::ExtSensOffs, Rule::SensorOffset},
    Field{"sensorFaultChangeThreshold", Id::OwFaultThrsh, Rule::Range},
    Field{"sensorFaultCountIgnore", Id::OwFaultCntIgn, Rule::Range},
    Field{"outsideSource", Id::OutTempSrc},
    Field{"useFeelsLikeTemp", Id::UsePerceivTemp},
    Field{"locationLat", Id::LocationLat},
    Field{"locationLng", Id::LocationLng},
    Field{"weatherApiKey", Id::WeatherApi},
    Field{"openWeatherMapApiKey", Id::OpenWeatherApi},
    Field{"sntpServer1", Id::SntpSrv1},
    Field{"sntpServer2", Id::SntpSrv2},
    Field{"sntpServer3", Id::SntpSrv3},
    Field{"mqttAddress", Id::MqttIp},
    Field{"mqttPort", Id::MqttPort},
    Field{"mqttUser", Id::MqttUser},
    Field{"mqttPassword", Id::MqttPass, Rule::NotEmpty},
    Field{"mqttUseTls", Id::MqttUseTls},
    Field{"mqttUseUniqueTopics", Id::MqttIdTopics},
    Field{"mqttConnectionTimeout", Id::MqttTimeout},
    Field{"mqttHaStatePeriod", Id::HaStatePeriod, Rule::Range},
    Field{"otMqttPub", Id::OtMqttOut},
    Field{"dispActBrightness", Id::DispActBright},
    Field{"dispDimBrightness", Id::DispDimBright},
    Field{"dispDimTimeout", Id::DispDimTout},
    Field{"dispOffTimeout", Id::DispOffTout},
    Field{"otSerialOut", Id::OtPrint},
    Field{"telemetryEn", Id::TelemetryEn},
    Field{"remoteBrokerUri", Id::RemoteBrkUri},
    Field{"remoteUser", Id::RemoteUser},
    Field{"remotePassword", Id::RemotePass},
    Field{"remoteTopicPrefix", Id::RmtTopicPfx},
};
/// Those with a function of their own whose name is not the storage key. Of the password only the hash is a setting.
constexpr std::array kOtherFields = {Field{"chMax", Id::ChLimit}, Field{"webAuthPass", Id::WebAuthHash}};

// Functions marked noinline keep their stack frames apart, so that the frames of a request do not add up in one.

template <typename Whole>
[[gnu::noinline]] std::optional<Value> read_whole(const JsonValue& value) {
    const std::optional<std::int64_t> whole = whole_of(value);
    return whole.has_value() && std::in_range<Whole>(*whole) ? std::optional<Value>(static_cast<Whole>(*whole))
                                                             : std::nullopt;
}

/// The stored form of a sensor offset: the nearest step, a half one goes towards 0; negative ones in two's complement.
std::uint8_t offset_steps(float offset_k) {
    constexpr float kHalf = 0.5F;
    const float steps = std::ceil((std::fabs(offset_k) * kOffsetStepsPerK) - kHalf);
    return static_cast<std::uint8_t>(static_cast<std::int8_t>(offset_k < 0.0F ? -steps : steps));
}

/// The fraction of a limit of the room setpoint is cut off: 5.9 gives 5.
[[gnu::noinline]] std::optional<std::uint8_t> room_limit(Id id, const JsonValue& value) {
    const std::optional<float> number = number_of(value);
    return number.has_value() && is_in_range(id, *number) ? std::optional(static_cast<std::uint8_t>(*number))
                                                          : std::nullopt;
}

[[gnu::noinline]] std::optional<std::uint8_t> sensor_offset(const JsonValue& value) {
    constexpr float kMostK = 6.3F;
    const std::optional<float> number = number_of(value);
    return number.has_value() && std::fabs(*number) <= kMostK ? std::optional(offset_steps(*number)) : std::nullopt;
}

[[gnu::noinline]] bool take_if_usable(Settings& settings, Id id, const JsonValue& value,
                                      const SettingsDeviations& fixes) {
    const std::optional<Value> read = read_value(settings, id, value);
    const bool usable = read.has_value() && is_usable(id, *read, fixes);
    if (usable) {
        take_read_value(settings, id, *read);
    }
    return usable;
}

/// False if the value cannot be taken.
[[gnu::noinline]] bool apply(Settings& settings, const Field& field, const JsonValue& value,
                             const SettingsDeviations& fixes) {
    const float number = number_of(value).value_or(std::numeric_limits<float>::quiet_NaN());
    switch (field.rule) {
        case Rule::RoomLimit:
        case Rule::SensorOffset:
            if (const std::optional<std::uint8_t> stored =
                    field.rule == Rule::RoomLimit ? room_limit(field.id, value) : sensor_offset(value)) {
                return settings.set(field.id, *stored);
            }
            return false;
        case Rule::Range:
            if (!is_in_range(field.id, number)) {
                return false;
            }
            break;
        case Rule::NotZero:
            if (number == 0.0F) {
                return false;
            }
            break;
        case Rule::NotEmpty:
            if (text_equals(value.raw, "")) {
                return true;  // nothing given
            }
            break;
        case Rule::Any:
            break;
    }
    return take_if_usable(settings, field.id, value, fixes);
}

[[gnu::noinline]] std::optional<std::uint8_t> sent_room_limit(const JsonBody& body, std::string_view name, Id id) {
    return room_limit(id, find_member(body, name));
}

/// False if the request would leave limits of the room setpoint that are equal or the wrong way round.
[[gnu::noinline]] bool room_limits_fit(const Settings& settings, const JsonBody& body) {
    const std::optional<std::uint8_t> lowest = sent_room_limit(body, "roomSpMin", Id::RoomSpMin);
    const std::optional<std::uint8_t> highest = sent_room_limit(body, "roomSpMax", Id::RoomSpMax);
    const bool none_sent = !lowest.has_value() && !highest.has_value();
    return none_sent ||
           lowest.value_or(settings.get<Id::RoomSpMin>()) < highest.value_or(settings.get<Id::RoomSpMax>());
}

/// CH min. In the original the manual setpoint follows the value that was sent, also if a lower one was stored.
[[gnu::noinline]] void set_lowest_flow(Settings& settings, float sent_c, const SettingsDeviations& fixes) {
    const float highest_c = settings.get<Id::ChLimit>();
    float stored_c = sent_c < kLowestFlowC ? 0.0F : sent_c;
    if (highest_c > 0.0F && stored_c > highest_c) {
        stored_c = highest_c;
    }
    settings.set<Id::ChMin>(stored_c);
    const float lowest_c = fixes.manual_follows_real_limits ? stored_c : sent_c;
    if (settings.get<Id::ManualSetpoint>() < lowest_c) {
        settings.set<Id::ManualSetpoint>(lowest_c);
    }
}

/// CH max. The manual setpoint follows it down, in the original also to 0, which means "no limit".
[[gnu::noinline]] void set_highest_flow(Settings& settings, float sent_c, const SettingsDeviations& fixes) {
    settings.set<Id::ChLimit>(sent_c);
    const bool is_limit = sent_c > kLowestFlowC || !fixes.manual_follows_real_limits;
    if (is_limit && settings.get<Id::ManualSetpoint>() > sent_c) {
        settings.set<Id::ManualSetpoint>(sent_c);
    }
}

[[gnu::noinline]] std::optional<float> sent_flow(const JsonBody& body, const char* name, NotTaken& not_taken,
                                                 const SettingsDeviations& fixes) {
    const JsonValue sent = find_member(body, name);
    const std::optional<float> number = fixes.finite_numbers_only ? number_of(sent) : any_number_of(sent);
    not_taken.note(name, sent, number.has_value());
    return number;
}

[[gnu::noinline]] void take_flow_limits(Settings& settings, const JsonBody& body, NotTaken& not_taken,
                                        const SettingsDeviations& fixes) {
    if (const std::optional<float> sent_c = sent_flow(body, "chMin", not_taken, fixes)) {
        set_lowest_flow(settings, *sent_c, fixes);
    }
    if (const std::optional<float> sent_c = sent_flow(body, "chMax", not_taken, fixes)) {
        set_highest_flow(settings, *sent_c, fixes);
    }
}

/// An integral of 0 cannot be set.
[[gnu::noinline]] void take_integral(const JsonBody& body, ConfigOutcome& outcome) {
    const JsonValue sent = find_member(body, "pidIntegral");
    const std::optional<float> integral = number_of(sent);
    outcome.integral = integral == 0.0F ? std::nullopt : integral;
    outcome.not_taken.note("pidIntegral", sent, outcome.integral.has_value());
}

/// The new password of the web page. One that cannot be read or is empty counts as not sent.
[[gnu::noinline]] std::optional<JsonValue> sent_password(const JsonBody& body) {
    const JsonValue password = find_member(body, "webAuthPass");
    const bool is_password = password.type == JsonValue::Type::Text && !text_equals(password.raw, "");
    return is_password ? std::optional(password) : std::nullopt;
}

/// Goes through all characters, because an escape takes more room than what it stands for.
[[gnu::noinline]] bool is_too_long(const JsonValue& password) {
    JsonCharacters characters(password.raw);
    std::size_t length = 0;
    while (length <= kLongestPassword && characters.next().has_value()) {
        ++length;
    }
    return length > kLongestPassword;
}

[[gnu::noinline]] bool has_password(const Settings& settings, const SettingsDeviations& fixes) {
    const std::string_view hash = settings.get<Id::WebAuthHash>();
    return fixes.backup_checked ? is_password_hash(hash) : !hash.empty();
}

[[gnu::noinline]] Refusal reason_to_refuse(const Settings& settings, const JsonBody& body,
                                           const SettingsDeviations& fixes) {
    if (is_refused(body, fixes)) {
        return Refusal::BrokenJson;
    }
    if (fixes.room_limits_checked && !room_limits_fit(settings, body)) {
        return Refusal::RoomLimits;
    }
    const std::optional<JsonValue> password = sent_password(body);
    const bool too_long = fixes.password_length_checked && password.has_value() && is_too_long(*password);
    return too_long ? Refusal::PasswordTooLong : Refusal::None;
}

[[gnu::noinline]] void take_password(const JsonBody& body, ConfigOutcome& outcome) {
    outcome.new_password = sent_password(body);
    const JsonValue password = find_member(body, "webAuthPass");
    outcome.not_taken.note("webAuthPass", password, password.type == JsonValue::Type::Text);
}

/// To be called after take_password().
[[gnu::noinline]] void take_login(Settings& settings, const JsonBody& body, ConfigOutcome& outcome,
                                  const SettingsDeviations& fixes) {
    const JsonValue sent = find_member(body, "webAuthEn");
    const std::optional<bool> login = flag_of(sent);
    const bool has_hash = has_password(settings, fixes);
    const bool acts_now = login.has_value() && (!*login || has_hash);
    if (acts_now) {
        settings.set<Id::WebAuthEn>(*login);
    }
    outcome.login_waits = login == true && !has_hash && outcome.new_password.has_value();
    outcome.not_taken.note("webAuthEn", sent, acts_now || outcome.login_waits);
}

}  // namespace

std::optional<Value> read_value(Settings& settings, Id id, const JsonValue& value) {
    switch (type_of(id)) {
        case Type::Flag:
            return flag_of(value);
        case Type::Byte:
            return read_whole<std::uint8_t>(value);
        case Type::Whole:
            return read_whole<std::int32_t>(value);
        case Type::Number:
            return number_of(value);
        case Type::Text:
            break;
    }
    const std::span<char> buffer = settings.text_buffer();
    const std::optional<std::size_t> length = decode_text(value, buffer);
    return length.has_value() ? std::optional<Value>(std::string_view(buffer.data(), *length)) : std::nullopt;
}

void take_read_value(Settings& settings, Id id, const Value& value) {
    if (const std::string_view* text = std::get_if<std::string_view>(&value)) {
        settings.take_text(id, text->size());
    } else if (const float* number = std::get_if<float>(&value)) {
        static_cast<void>(settings.set(id, kept_form(id, *number)));  // cannot fail, as below
    } else {
        static_cast<void>(settings.set(id, value));  // cannot fail: read_value returns the right type
    }
}

bool take_value(Settings& settings, Id id, const JsonValue& value) {
    const std::optional<Value> read = read_value(settings, id, value);
    if (read.has_value()) {
        take_read_value(settings, id, *read);
    }
    return read.has_value();
}

JsonReading reading_with(JsonReading allowed, const SettingsDeviations& fixes) {
    return fixes.broken_json_refused ? allowed : JsonReading::AsTheOriginal;
}

bool is_refused(const JsonBody& body, const SettingsDeviations& fixes) {
    return fixes.broken_json_refused && json_break(body).has_value();
}

ConfigOutcome save_config(Settings& settings, std::string_view text, const SettingsDeviations& fixes) {
    const JsonBody body{text, reading_with(JsonReading::MissingValuesAllowed, fixes)};
    ConfigOutcome outcome;
    outcome.refusal = reason_to_refuse(settings, body, fixes);
    if (outcome.refusal != Refusal::None) {
        return outcome;
    }
    for (const Field& field : kFields) {
        const JsonValue value = find_member(body, field.name);
        outcome.not_taken.note(field.name, value, apply(settings, field, value, fixes));
    }
    take_flow_limits(settings, body, outcome.not_taken, fixes);
    take_integral(body, outcome);
    take_password(body, outcome);
    take_login(settings, body, outcome, fixes);
    put_right(settings, fixes);
    if (!fixes.left_out_told) {
        outcome.not_taken.forget_all();
    }
    return outcome;
}

std::string_view config_name(Id id) {
    if (const auto* const field = std::ranges::find(kFields, id, &Field::id); field != kFields.end()) {
        return field->name;
    }
    const auto* const other = std::ranges::find(kOtherFields, id, &Field::id);
    return other != kOtherFields.end() ? other->name : row_of(id).key;
}

bool store_password_hash(Settings& settings, const ConfigOutcome& outcome, std::string_view hash) {
    if (!is_password_hash(hash) || !settings.set(Id::WebAuthHash, hash)) {
        return false;
    }
    if (outcome.login_waits) {
        settings.set<Id::WebAuthEn>(true);
    }
    return true;
}

}  // namespace ot3::settings
