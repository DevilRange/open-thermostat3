#include "stand_in_link.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

#include "ot3/elapsed.h"

namespace ot3::sim {

namespace {

constexpr std::uint32_t kPauseMs = 500;
constexpr std::uint32_t kGiveUpMs = 2000;
constexpr std::uint32_t kLostMs = 60'000;
constexpr int kUnknownIsFinal = 3;
constexpr std::uint8_t kHeatingBit = 0x01;
constexpr std::uint8_t kHotWaterBit = 0x02;
constexpr std::uint8_t kFullModulation = 100;
constexpr std::uint8_t kLowestLimitC = 11;
constexpr std::uint8_t kRoomSetpointId = 16;
constexpr std::uint8_t kRoomTemperatureId = 24;
constexpr std::size_t kTemperatureOffset = 4;  // in the sensor frame, after the boiler status

constexpr std::array<std::uint8_t, 4> kFast{data_id::kStatus, data_id::kFlowSetpoint, data_id::kFlowTemperature,
                                            data_id::kModulation};
constexpr std::array<std::uint8_t, 10> kSlow{data_id::kHotWaterBounds,     data_id::kBoilerConfig,
                                             data_id::kFlowBounds,         data_id::kMaxFlowSetpoint,
                                             data_id::kOutsideTemperature, kRoomSetpointId,
                                             kRoomTemperatureId,           data_id::kHotWaterSetpoint,
                                             data_id::kMaxModulation,      data_id::kReturnTemperature};

std::uint8_t whole(float value) {
    return static_cast<std::uint8_t>(value);
}

}  // namespace

void StandInLink::start(std::uint32_t now_ms, StartReason reason) {
    memory_ = {};
    memory_.last_answer_ms = now_ms;
    memory_.deadline_ms = now_ms;
    memory_.silent = faults_.silent_after_restart && reason == StartReason::Restart;
}

float StandInLink::boiler_limit_c() const {
    return std::min(memory_.max_setpoint_c, memory_.upper_bound_c);
}

std::optional<float> StandInLink::take_external() {
    const std::optional<float> value_c = memory_.external_c;
    memory_.external_c.reset();
    return value_c;
}

void StandInLink::take(std::uint32_t now_ms, std::span<const std::uint8_t> bytes) {
    for (const std::uint8_t byte : bytes) {
        const std::optional<UartFrame> frame = memory_.reader.push(byte);
        if (!frame) {
            continue;
        }
        const std::span<const std::uint8_t> payload{frame->payload};
        if (frame->id == frame_id::kOpenThermAnswer && payload.size() == sizeof(std::uint32_t) + 1) {
            take_answer(now_ms, payload);
        }
        if (frame->id == frame_id::kSensors && payload.size() >= kTemperatureOffset + sizeof(float)) {
            memory_.external_c = std::bit_cast<float>(
                from_little_endian(payload.subspan(kTemperatureOffset).first<sizeof(std::uint32_t)>()));
        }
    }
    if (has_elapsed(now_ms, memory_.last_answer_ms, kLostMs + 1) && !faults_.ignores_loss) {
        memory_.lost = true;
    }
}

void StandInLink::take_answer(std::uint32_t now_ms, std::span<const std::uint8_t> payload) {
    memory_.waiting = false;
    memory_.deadline_ms = now_ms + kPauseMs;
    const std::uint32_t bits = from_little_endian(payload.first<sizeof(std::uint32_t)>());
    if (!parity_is_even(bits) || unpack(bits).type < WordType::ReadAck) {
        return;
    }
    memory_.last_answer_ms = now_ms;
    memory_.lost = false;
    take_values(unpack(bits));
}

void StandInLink::take_values(const Word& answer) {
    if (answer.id == data_id::kOutsideTemperature) {
        take_outside(answer);
        return;
    }
    if (answer.id == data_id::kHotWaterBounds && answer.type == WordType::ReadAck) {
        take_hot_water_range(answer);
        return;
    }
    if (answer.id == data_id::kMaxFlowSetpoint && answer.type == WordType::WriteAck && restores_limit_) {
        limit_written_ = false;
        restores_limit_ = false;
    }
    const bool is_limit = answer.id == data_id::kFlowBounds || answer.id == data_id::kMaxFlowSetpoint;
    const bool is_report = answer.type == WordType::ReadAck;  // an acknowledge repeats only what was written
    if (!is_limit || !is_report || answer.high() < kLowestLimitC) {
        return;
    }
    memory_.upper_bound_known = memory_.upper_bound_known || answer.id == data_id::kFlowBounds;
    (answer.id == data_id::kFlowBounds ? memory_.upper_bound_c : memory_.max_setpoint_c) = answer.high();
}

/// A range that makes no sense changes nothing (spec 02, D7).
void StandInLink::take_hot_water_range(const Word& answer) {
    constexpr int kHighestPossibleC = 100;
    constexpr int kUselessC = 30;
    constexpr int kHighestLowerBoundC = 60;
    const int highest_c = answer.high();
    const int lowest_c = answer.data & 0xFF;
    if (!faults_.ignores_hot_water_range && lowest_c < highest_c && highest_c <= kHighestPossibleC &&
        highest_c > kUselessC && lowest_c <= kHighestLowerBoundC) {
        memory_.hot_water_lowest_c = static_cast<float>(lowest_c);
        memory_.hot_water_highest_c = static_cast<float>(highest_c);
    }
}

void StandInLink::take_outside(const Word& answer) {
    if (answer.type == WordType::UnknownDataId) {
        ++memory_.outside_unknown;
        if (memory_.outside_unknown >= kUnknownIsFinal) {
            memory_.outside_c.reset();  // no longer asked for, so the last value would stay for ever
        }
        return;
    }
    memory_.outside_unknown = answer.type == WordType::ReadAck ? 0 : memory_.outside_unknown;
    const auto value_c = static_cast<float>(from_f88(answer.data));
    outside_seen_ = outside_seen_ || (answer.type == WordType::ReadAck && value_c != 0.0F);
    const bool valid = answer.type == WordType::ReadAck && outside_seen_;
    memory_.outside_c = valid ? std::optional{value_c} : std::nullopt;
}

bool StandInLink::deadline_passed(std::uint32_t now_ms) const {
    if (faults_.compares_directly) {
        return now_ms > memory_.deadline_ms;
    }
    return static_cast<std::int32_t>(now_ms - memory_.deadline_ms) >= 0;
}

std::uint8_t StandInLink::next_id() {
    const std::size_t position = memory_.next;
    memory_.next = (memory_.next + 1) % (kFast.size() + 1);
    if (position < kFast.size()) {
        return kFast.at(position);
    }
    const std::uint8_t slow = kSlow.at(memory_.next_slow);
    memory_.next_slow = (memory_.next_slow + 1) % kSlow.size();
    const bool given_up = slow == data_id::kOutsideTemperature && memory_.outside_unknown >= kUnknownIsFinal;
    return given_up ? data_id::kPressure : slow;
}

Word StandInLink::limit_word(float user_limit_c) {
    const bool has_limit = user_limit_c > 0.0F;
    limit_written_ = limit_written_ || has_limit;
    restores_limit_ = limit_written_ && !has_limit;
    limit_is_read_ = !limit_is_read_;
    if (limit_is_read_ || !memory_.upper_bound_known || !limit_written_) {
        return {.type = WordType::ReadData, .id = data_id::kMaxFlowSetpoint, .data = 0};
    }
    const float limit_c = has_limit ? std::min(user_limit_c, memory_.upper_bound_c) : memory_.upper_bound_c;
    return {.type = WordType::WriteData, .id = data_id::kMaxFlowSetpoint, .data = bytes(whole(limit_c), 0)};
}

Word StandInLink::build(std::uint8_t id, const Orders& orders) {
    const auto write = [id](std::uint16_t data) { return Word{.type = WordType::WriteData, .id = id, .data = data}; };
    const Word read{.type = WordType::ReadData, .id = id, .data = 0};
    switch (id) {
        case data_id::kStatus: {
            memory_.first_heating = memory_.first_heating.value_or(orders.heating);
            const bool heating = faults_.heating_bit_stuck ? *memory_.first_heating : orders.heating;
            const int bits = (heating ? kHeatingBit : 0) | (orders.hot_water ? kHotWaterBit : 0);
            return {.type = WordType::ReadData, .id = id, .data = bytes(static_cast<std::uint8_t>(bits), 0)};
        }
        case data_id::kFlowSetpoint:
            return write(f88(std::isfinite(orders.flow_c) ? static_cast<double>(orders.flow_c) : 0.0));
        case data_id::kMaxModulation:
            return write(bytes(kFullModulation, 0));
        case kRoomSetpointId:
            return write(f88(static_cast<double>(orders.room_target_c)));
        case kRoomTemperatureId:
            return orders.room_c ? write(f88(static_cast<double>(*orders.room_c))) : read;
        case data_id::kHotWaterSetpoint:
            return orders.hot_water ? write(bytes(whole(std::clamp(orders.hot_water_c, memory_.hot_water_lowest_c,
                                                                   memory_.hot_water_highest_c)),
                                                  0))
                                    : read;
        case data_id::kMaxFlowSetpoint:
            return limit_word(orders.user_limit_c);
        default:
            return read;
    }
}

void StandInLink::send(std::uint32_t now_ms, const Orders& orders, std::vector<std::uint8_t>& to_stm32) {
    if (memory_.silent || !deadline_passed(now_ms)) {
        return;
    }
    memory_.waiting = true;
    memory_.deadline_ms = now_ms + kGiveUpMs;
    append_frame(to_stm32, frame_id::kOpenThermRequest, little_endian(pack(build(next_id(), orders))));
}

}  // namespace ot3::sim
