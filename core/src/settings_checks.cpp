#include "ot3/settings_checks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <variant>

#include "ot3/control_settings.h"
#include "ot3/json_reader.h"
#include "ot3/settings_requests.h"
#include "ot3/storage.h"
#include "ot3/warm_up_rate.h"

namespace ot3::settings {

namespace {

struct RangeOf {
    Id id{};
    Range range;
};

using Burner = control::BurnerProtectionSettings;
constexpr float as_float(std::uint8_t number) {
    return static_cast<float>(number);
}

/// What `/save-config` takes: the first six as in the original, the others are ours.
constexpr std::array kRanges = {
    RangeOf{Id::HaStatePeriod, {1.0F, 255.0F}},
    RangeOf{Id::RoomSpMin, {5.0F, 30.0F}},
    RangeOf{Id::RoomSpMax, {5.0F, 30.0F}},
    RangeOf{Id::RoomSpStep, {0.01F, 1.0F}},
    RangeOf{Id::OwFaultThrsh, {0.0F, 10.0F}},
    RangeOf{Id::OwFaultCntIgn, {0.0F, 10.0F}},
    RangeOf{Id::BoostDelta, {0.5F, 5.0F}},
    RangeOf{Id::BoostMinutes, {15.0F, 720.0F}},
    RangeOf{Id::PidFloor, {0.0F, 60.0F}},
    RangeOf{Id::BurnerProt, {0.0F, as_float(Burner::kHighestLevel)}},
    RangeOf{Id::BpRest, {as_float(Burner::kShortestRestMinutes), as_float(Burner::kLongestRestMinutes), true}},
    RangeOf{Id::BpLimit, {Burner::kLowestLimitK, Burner::kHighestLimitK, true}},
};

constexpr float kLowest = std::numeric_limits<float>::lowest();
constexpr float kHighest = std::numeric_limits<float>::max();

/// Outside of these a number has no meaning, does not fit into its place, turns the control around or takes away its
/// end (docs/design-decisions.md, 59). The limits of the page are narrower: what is only strange stays in use.
constexpr std::array kSensible = {
    RangeOf{Id::HeatingAlgo, {0.0F, 3.0F}},       RangeOf{Id::OutTempSrc, {0.0F, 6.0F}},
    RangeOf{Id::ApplType, {0.0F, 3.0F}},          RangeOf{Id::OtMqttOut, {0.0F, 4.0F}},
    RangeOf{Id::LegionellaDay, {0.0F, 6.0F}},     RangeOf{Id::MinBurnSec, {0.0F, 65535.0F}},
    RangeOf{Id::MinOffSec, {0.0F, 65535.0F}},     RangeOf{Id::MaxCyclesH, {1.0F, 255.0F}},
    RangeOf{Id::MaxPreheatMin, {0.0F, kHighest}}, RangeOf{Id::PidKp, {0.0F, kHighest}},
    RangeOf{Id::PidKi, {0.0F, kHighest}},         RangeOf{Id::TrimAuth, {0.0F, kHighest}},
    RangeOf{Id::RampLimit, {0.0F, kHighest}},     RangeOf{Id::FrostTemp, {kLowest, 30.0F}},
    RangeOf{Id::DhwSp, {0.0F, 100.0F}},           RangeOf{Id::MqttPort, {0.0F, 65535.0F}},
    RangeOf{Id::TempSource, {0.0F, 3.0F}},        RangeOf{Id::ModLevel, {0.0F, 100.0F}},
    RangeOf{Id::MemberId, {0.0F, 255.0F}},        RangeOf{Id::RoomSpStep, {0.01F, kHighest}},
    RangeOf{Id::RoomSpMin, {kLowest, 30.0F}},     RangeOf{Id::RoomSpMax, {5.0F, 30.0F}},
    RangeOf{Id::OwFaultCntIgn, {0.0F, 10.0F}},    RangeOf{Id::LearnM0, {schedule::kLowestRate, schedule::kHighestRate}},
};

/// Hexadecimal, in lower case.
bool is_digit(char character) {
    return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
}

float number_in(const Value& value) {
    if (const float* number = std::get_if<float>(&value)) {
        return *number;
    }
    if (const std::int32_t* whole = std::get_if<std::int32_t>(&value)) {
        return static_cast<float>(*whole);
    }
    const std::uint8_t* const byte = std::get_if<std::uint8_t>(&value);
    return byte != nullptr ? static_cast<float>(*byte) : 0.0F;
}

/// What the learning can give: nothing (up to 1), or the lowest flow with an emitter limit to the highest without one
/// (spec 04, 4.13). Only emitter limits outside of these two would let it give something else.
bool can_be_learned(float flow_c) {
    constexpr Range kNothing{kLowest, 1.0F};
    constexpr Range kLearned{28.0F, 85.0F};
    return (flow_c >= kNothing.lowest && flow_c <= kNothing.highest) ||
           (flow_c >= kLearned.lowest && flow_c <= kLearned.highest);
}

bool is_within(const Range& range, float number) {
    return (number >= range.lowest && number <= range.highest) || (range.or_zero && number == 0.0F);
}

bool is_sensible(Id id, const Value& value) {
    const auto* const found = std::ranges::find(kSensible, id, &RangeOf::id);
    const float number = number_in(value);
    if (id == Id::LearnFad) {
        return can_be_learned(number);
    }
    return found == kSensible.end() || is_within(found->range, number);
}

/// Of the texts for the modes and the password only some mean anything, and no offset is larger than 6.3 K.
bool has_meaning(Id id, const Value& value) {
    constexpr int kMostOffsetSteps = 126;  // 6.3 K
    if (const std::string_view* text = std::get_if<std::string_view>(&value)) {
        return (id != Id::ChMode || is_heating_mode(*text)) && (id != Id::DhwMode || is_hot_water_mode(*text)) &&
               (id != Id::WebAuthHash || text->empty() || is_password_hash(*text));
    }
    if (id == Id::IntSensOffs || id == Id::ExtSensOffs) {
        return std::abs(static_cast<std::int8_t>(*std::get_if<std::uint8_t>(&value))) <= kMostOffsetSteps;
    }
    return true;
}

}  // namespace

std::optional<Range> range_of(Id id) {
    const auto* const found = std::ranges::find(kRanges, id, &RangeOf::id);
    return found == kRanges.end() ? std::nullopt : std::optional(found->range);
}

bool is_in_range(Id id, float number) {
    const std::optional<Range> range = range_of(id);
    return range.has_value() && is_within(*range, number);
}

bool is_password_hash(std::string_view text) {
    return text.size() == kPasswordHashLength &&
           std::ranges::all_of(text, [](char digit) { return is_digit(digit) || (digit >= 'A' && digit <= 'F'); });
}

bool is_sensor_address(std::string_view text) {
    constexpr std::string_view kForm = "xx:xx:xx:xx:xx:xx";
    return std::ranges::equal(text, kForm, [](char character, char expected) {
        return expected == 'x' ? is_digit(character) : character == expected;
    });
}

bool is_schedule(std::string_view text) {
    JsonCursor cursor(text, JsonReading::AsTheOriginal);
    const JsonValue value = cursor.value();
    return !cursor.broken() && value.type == JsonValue::Type::Object;
}

float kept_form(Id id, float value) {
    constexpr float kLowestFlowC = 10.0F;
    return id == Id::PidFloor && value < kLowestFlowC ? 0.0F : value;
}

bool is_usable(Id id, const Value& value, const SettingsDeviations& fixes) {
    if (id == Id::RoomTempFilter && fixes.filter_factor_checked) {
        const float factor = number_in(value);
        return factor > 0.0F && factor <= 1.0F;
    }
    if (id == Id::Schedule) {
        const std::string_view text = *std::get_if<std::string_view>(&value);
        return (!fixes.schedule_checked || is_schedule(text)) &&
               (!fixes.long_schedule_refused || text.size() <= Storage::kLongestText);
    }
    if (id == Id::BleSensorAddr && fixes.sensor_address_checked) {
        const std::string_view text = *std::get_if<std::string_view>(&value);
        return text.empty() || is_sensor_address(text);
    }
    if (is_ours(id)) {
        return !range_of(id).has_value() || is_in_range(id, number_in(value));
    }
    return (!fixes.senseless_refused || is_sensible(id, value)) && (!fixes.backup_checked || has_meaning(id, value));
}

}  // namespace ot3::settings
