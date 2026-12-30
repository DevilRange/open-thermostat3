#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "ot3/hold.h"
#include "ot3/json_reader.h"
#include "ot3/json_text.h"

namespace ot3::schedule {

namespace {

using settings::Refusal;

// Not inlined, to keep the stack of the test builds small.

[[gnu::noinline]] std::optional<HoldMode> mode_of(const JsonValue& name) {
    constexpr std::array kModes = {HoldMode::Off, HoldMode::Boost, HoldMode::Away, HoldMode::Vacation};
    const auto* const found = std::ranges::find_if(kModes, [&name](HoldMode mode) {
        return name.type == JsonValue::Type::Text && text_equals(name.raw, text_of(mode));
    });
    return found == kModes.end() ? std::nullopt : std::optional(*found);
}

/// The way of the original: only whole numbers of 32 bits without a sign, everything else is not given.
[[gnu::noinline]] std::uint32_t whole_minutes(const JsonValue& minutes) {
    const std::int64_t whole = whole_of(minutes).value_or(0);
    return std::in_range<std::uint32_t>(whole) ? std::min(static_cast<std::uint32_t>(whole), kMostHoldMinutes) : 0;
}

[[gnu::noinline]] Refusal take_temperature(const JsonValue& sent, const ScheduleDeviations& fixes,
                                           HoldRequest& request) {
    if (sent.type == JsonValue::Type::Text && fixes.hold_numbers_checked) {
        request.temperature_c = number_in_text(sent);
    } else {
        request.temperature_c = fixes.finite_numbers_only ? number_of(sent) : any_number_of(sent);
    }
    const bool is_good = sent.type == JsonValue::Type::Null || request.temperature_c.has_value();
    return is_good || !fixes.hold_numbers_checked ? Refusal::None : Refusal::HoldTemperature;
}

/// 0 stands for the usual time, so a part of a minute must not become 0.
[[gnu::noinline]] Refusal take_minutes(const JsonValue& sent, const ScheduleDeviations& fixes, HoldRequest& request) {
    if (!fixes.hold_numbers_checked) {
        request.minutes = whole_minutes(sent);
        return Refusal::None;
    }
    if (sent.type == JsonValue::Type::Null) {
        return Refusal::None;
    }
    const std::optional<float> minutes =
        sent.type == JsonValue::Type::Text ? number_in_text(sent) : any_number_of(sent);
    if (!minutes.has_value()) {
        return Refusal::HoldMinutes;
    }
    if (*minutes < 0.0F) {
        return Refusal::HoldMinutesBelowZero;
    }
    request.minutes = static_cast<std::uint32_t>(std::min(std::ceil(*minutes), static_cast<float>(kMostHoldMinutes)));
    return Refusal::None;
}

[[gnu::noinline]] Refusal take_request(const JsonBody& body, const ScheduleDeviations& fixes, HoldRequest& request) {
    const std::optional<HoldMode> mode = mode_of(find_member(body, "mode"));
    if (!mode.has_value()) {
        return Refusal::HoldMode;
    }
    request.mode = *mode;
    if (request.mode == HoldMode::Off) {
        return Refusal::None;
    }
    const Refusal refusal = take_temperature(find_member(body, "temp"), fixes, request);
    return refusal == Refusal::None ? take_minutes(find_member(body, "minutes"), fixes, request) : refusal;
}

}  // namespace

std::string_view text_of(HoldMode mode) {
    switch (mode) {
        case HoldMode::Boost:
            return "boost";
        case HoldMode::Away:
            return "away";
        case HoldMode::Vacation:
            return "vacation";
        case HoldMode::Off:
            break;
    }
    return "off";
}

SentHold read_hold_request(std::string_view text, const ScheduleDeviations& fixes) {
    const JsonBody body{text, fixes.broken_json_refused ? JsonReading::SlipsAllowed : JsonReading::AsTheOriginal};
    SentHold sent;
    const bool is_refused = fixes.broken_json_refused && json_break(body).has_value();
    sent.refusal = is_refused ? Refusal::BrokenJson : take_request(body, fixes, sent.request);
    return sent;
}

}  // namespace ot3::schedule
