#include "ot3/ot_schedule.h"

#include <array>
#include <span>

namespace ot3::link {

namespace {

// Places of the wheel (spec 02, 4.8): SLOW, SPECIAL, 0, 25, 1, 17.
constexpr std::size_t kWheelSlow = 0;
constexpr std::size_t kWheelSpecial = 1;
constexpr std::array<std::uint8_t, 4> kWheelFixed = {
    data_id::kStatus,
    data_id::kBoilerTemperature,
    data_id::kFlowSetpoint,
    data_id::kModulation,
};
constexpr std::size_t kWheelSize = 2 + kWheelFixed.size();

constexpr std::array<std::uint8_t, 26> kSlowIds = {
    3, 2, 49, 57, 15, 124, 126, 6, 48, 56, 26, 32, 14, 28, 24, 16, 18, 27, 33, 5, 116, 120, 127, 125, 9, 100,
};
constexpr std::size_t kStartIds = 9;

std::optional<std::uint8_t> special_id(const ScheduleConditions& conditions, const CapabilityMap& capabilities) {
    if (conditions.boiler_fault) {
        return data_id::kFaultFlags;
    }
    if (conditions.cooling_in_use && !capabilities.is_unsupported(data_id::kCoolingLevel)) {
        return data_id::kCoolingLevel;
    }
    return std::nullopt;
}

bool is_left_out(std::uint8_t id, const ScheduleConditions& conditions) {
    return (id == data_id::kMaxModulation && conditions.leave_out_max_modulation) ||
           (id == data_id::kDhwSetpoint && conditions.leave_out_dhw_setpoint) ||
           (id == data_id::kRoomTemperature && conditions.leave_out_room_temperature);
}

}  // namespace

void Schedule::advance(const ScheduleConditions& conditions, const CapabilityMap& capabilities) {
    // Ends soon: the fixed IDs of the wheel and most slow IDs are never left out.
    std::optional<std::uint8_t> id;
    while (!id.has_value() || is_left_out(*id, conditions)) {
        id = take_wheel_entry(conditions, capabilities);
    }
    next_id_ = *id;
}

std::optional<std::uint8_t> Schedule::take_wheel_entry(const ScheduleConditions& conditions,
                                                       const CapabilityMap& capabilities) {
    const std::size_t place = wheel_index_;
    std::optional<std::uint8_t> id;
    if (place == kWheelSlow) {
        id = take_slow_id(capabilities);
    } else if (place == kWheelSpecial) {
        id = special_id(conditions, capabilities);
    } else {
        id = std::span(kWheelFixed)[place - 2];
    }
    if (!is_starting_) {
        wheel_index_ = (place + 1) % kWheelSize;
    }
    return id;
}

std::uint8_t Schedule::take_slow_id(const CapabilityMap& capabilities) {
    std::optional<std::uint8_t> id;
    while (!id.has_value() || capabilities.is_unsupported(*id)) {
        id = std::span(kSlowIds)[slow_index_];
        slow_index_ = (slow_index_ + 1) % kSlowIds.size();
        if (slow_index_ >= kStartIds) {
            is_starting_ = false;
        }
    }
    return *id;
}

}  // namespace ot3::link
