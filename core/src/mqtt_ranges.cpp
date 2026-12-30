#include "ot3/mqtt_ranges.h"

#include <algorithm>

namespace ot3::mqtt {

namespace {

// Spec 03d, 4.7, table "Climate".
constexpr float kLowestFlowC = 10.0F;
constexpr float kHighestFlowC = 80.0F;

float boiler_limit(std::uint8_t told_c, bool unknown_is_open) {
    const bool is_unknown = told_c == 0;
    return is_unknown && unknown_is_open ? kHighestFlowC : static_cast<float>(told_c);
}

}  // namespace

SetpointRange room_range(const settings::Settings& settings) {
    return {
        .lowest_c = static_cast<float>(settings.get<settings::Id::RoomSpMin>()),
        .highest_c = static_cast<float>(settings.get<settings::Id::RoomSpMax>()),
    };
}

SetpointRange manual_range(const settings::Settings& settings, const link::BoilerModel& boiler, bool unknown_is_open) {
    const float ch_max_c = settings.get<settings::Id::ChLimit>();
    float highest_c = std::min(boiler_limit(boiler.ch_upper_c, unknown_is_open),
                               boiler_limit(boiler.max_ch_setpoint_c, unknown_is_open));
    if (ch_max_c > kLowestFlowC) {  // 10 or less means "none"
        highest_c = std::min(highest_c, ch_max_c);
    }
    return {
        .lowest_c = std::max(kLowestFlowC, settings.get<settings::Id::ChMin>()),
        .highest_c = std::clamp(highest_c, kLowestFlowC, kHighestFlowC),
    };
}

SetpointRange hot_water_range() {
    return {.lowest_c = link::kDhwSetpointChoice.lower_c, .highest_c = link::kDhwSetpointChoice.upper_c};
}

float limited(float value_c, const SetpointRange& range) {
    return std::min(std::max(value_c, range.lowest_c), range.highest_c);
}

}  // namespace ot3::mqtt
