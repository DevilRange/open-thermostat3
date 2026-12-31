#include "expectation.h"

#include <algorithm>
#include <cmath>

namespace ot3::sim {

namespace {

constexpr std::int64_t kLinkLostMs = 60 * kSecondMs;    // spec 02, 4.12
constexpr std::int64_t kPassesMs = 3 * kSecondMs;       // one settings pass and one control pass, with some reserve
constexpr std::int64_t kSensorPollMs = 12 * kSecondMs;  // a value of the built-in sensor every 10 s (spec 01, 4.2)
constexpr double kFrostPossibleC =
    9.0;  // Hybrid's frost protection acts below 6 C (spec 04); some reserve for its filter

Expectation no_heating(Rule rule, std::int64_t grace_ms) {
    return {.kind = Expectation::Kind::NoHeating, .rule = rule, .grace_ms = grace_ms};
}

Expectation fixed_flow(Rule rule, double wanted_c, const Truth& truth, std::int64_t grace_ms) {
    const double flow_c = limited_flow(wanted_c, truth);
    if (flow_c <= kIdleFlowC) {
        return no_heating(rule, grace_ms);
    }
    return {.kind = Expectation::Kind::FixedFlow, .rule = rule, .flow_c = flow_c, .grace_ms = grace_ms};
}

/// Hybrid protects from frost also while heating is off (spec 01, 4.7, case 3, and spec 04, 4.10, step 2), but only
/// with a room value, and only if the filter can be that low.
bool frost_protection_possible(const Truth& truth) {
    const SourceTruth& room = truth.room;
    return truth.settings.algorithm == Algorithm::Hybrid && room.silent_ms <= room.limit_ms + kSensorPollMs &&
           truth.room_lately && truth.room_lately->lowest_c < kFrostPossibleC;
}

Expectation without_room(const Truth& truth, std::int64_t grace_ms) {
    if (truth.settings.heat_on_sensor_failure) {
        return fixed_flow(Rule::RoomFallback, static_cast<double>(truth.settings.sensor_failure_setpoint_c), truth,
                          grace_ms);
    }
    return no_heating(Rule::RoomFallback, grace_ms);
}

Expectation curve_without_outside(const Truth& truth, std::int64_t grace_ms) {
    if (uses_boiler_outside(truth.settings)) {
        return waits_for_boiler_outside(truth) ? no_heating(Rule::OutsideFallback, grace_ms) : Expectation{};
    }
    const bool waiting = !truth.outside_known && truth.outside.silent_ms < truth.outside.limit_ms - kSensorPollMs;
    return waiting ? no_heating(Rule::OutsideFallback, grace_ms) : Expectation{};
}

Expectation in_mode_heat(const Truth& truth, std::int64_t grace_ms) {
    const SourceTruth& room = truth.room;
    if (room.silent_ms > room.limit_ms) {
        return without_room(truth, grace_ms + kSensorPollMs);
    }
    if (room.silent_ms > room.limit_ms - kSensorPollMs) {
        return {};  // the limit counts from the last poll, so the sensor may have failed already
    }
    if (!truth.room_known) {  // it waits for the first value, or for the time limit
        return no_heating(Rule::RoomFallback, grace_ms);
    }
    if (room.good_ms > 0 && room.good_ms <= 2 * room.period_ms + kSensorPollMs) {
        return {};  // the sensor has only just come back: its failure may last until the next polls
    }
    if (room.pending) {
        return {};  // until the new source is good or failed, the old value or the old failure stays (spec 01, 8.4)
    }
    return truth.settings.algorithm == Algorithm::Curve ? curve_without_outside(truth, grace_ms) : Expectation{};
}

}  // namespace

double limited_flow(double wanted_c, const Truth& truth) {
    const double lowest_c = static_cast<double>(truth.settings.ch_min_c) < kIdleFlowC
                                ? kIdleFlowC
                                : static_cast<double>(truth.settings.ch_min_c);
    return std::min(std::max(wanted_c, lowest_c), truth.highest_flow_c);
}

double curve_flow(const UserSettings& settings, double outside_c) {
    return static_cast<double>(settings.curve_offset_c) + static_cast<double>(settings.curve_slope) * outside_c;
}

bool uses_boiler_outside(const UserSettings& settings) {
    return settings.outside_source == OutsideSource::Boiler || settings.outside_source == OutsideSource::BoilerDefault;
}

bool waits_for_boiler_outside(const Truth& truth) {
    const bool can_go_on = truth.outside_known && truth.outside_is_of_boiler;
    return uses_boiler_outside(truth.settings) && !truth.outside.has_value && !can_go_on;
}

bool counts_boiler_outside(const UserSettings& settings) {
    return uses_boiler_outside(settings) || settings.outside_source == OutsideSource::Diyless;
}

Expectation expected_output(const Truth& truth) {
    const std::int64_t grace_ms = kPassesMs + 2 * truth.tick_ms;
    if (truth.link_silent_ms > kLinkLostMs) {
        return no_heating(Rule::LinkFallback, grace_ms);
    }
    if (truth.link_silent_ms > kLinkLostMs - truth.tick_ms) {
        return {};  // the boiler's task notes the last answer up to half a step earlier, so it may be lost already
    }
    switch (truth.settings.mode) {
        case HeatingMode::Off:
        case HeatingMode::Cool:  // for the heating it is the same (spec 01, 4.7, case 3)
            return frost_protection_possible(truth) ? Expectation{} : no_heating(Rule::OffNeverHeats, grace_ms);
        case HeatingMode::Manual:
            return fixed_flow(Rule::RoomFallback, static_cast<double>(truth.settings.manual_setpoint_c), truth,
                              grace_ms);
        case HeatingMode::Heat:
            break;
    }
    return in_mode_heat(truth, grace_ms);
}

double room_filter_factor(const UserSettings& settings) {
    constexpr double kDefault = 0.00833;  // one time constant is 2 minutes (spec 01, 6)
    const auto factor = static_cast<double>(settings.room_filter_factor);
    return factor > 0.0 && factor <= 1.0 ? factor : kDefault;
}

}  // namespace ot3::sim
