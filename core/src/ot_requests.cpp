#include "ot3/ot_requests.h"

#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace ot3::link {

namespace {

constexpr std::uint16_t kProtocolVersion = 0x0433;
constexpr std::uint16_t kProductVersion = 0x0101;

constexpr unsigned kChBit = 0;
constexpr unsigned kDhwBit = 1;
constexpr unsigned kCoolingBit = 2;
constexpr unsigned kOutsideCompensationBit = 3;
constexpr unsigned kSummerBit = 5;

std::uint32_t read_word(std::uint8_t id) {
    return build_request(MessageType::ReadData, id, 0);
}

std::uint32_t write_word(std::uint8_t id, std::uint16_t data) {
    return build_request(MessageType::WriteData, id, data);
}

std::uint32_t write_or_read_word(std::uint8_t id, std::optional<std::uint8_t> value) {
    return value.has_value() ? write_word(id, from_high_byte(*value)) : read_word(id);
}

}  // namespace

Requests grant(const Requests& wishes, const BoilerModel& boiler, bool boiler_lost) {
    Requests granted = wishes;
    granted.heating = wishes.heating && !boiler_lost;
    granted.hot_water = wishes.hot_water && boiler.dhw_present;
    granted.cooling = wishes.cooling && boiler.cooling_supported && !boiler_lost;
    return granted;
}

std::uint8_t status_byte(const Requests& requests) {
    const auto bit = [](bool is_set, unsigned position) { return (is_set ? 1U : 0U) << position; };
    return static_cast<std::uint8_t>(
        bit(requests.heating, kChBit) | bit(requests.hot_water, kDhwBit) | bit(requests.cooling, kCoolingBit) |
        bit(requests.outside_compensation, kOutsideCompensationBit) | bit(requests.summer, kSummerBit));
}

std::uint32_t build_word(std::uint8_t id, const RequestValues& values, bool count_max_modulation,
                         RequestHistory& history) {
    switch (id) {
        case data_id::kStatus:
            return build_request(MessageType::ReadData, id, from_high_byte(values.master_status));
        case data_id::kFlowSetpoint:
            return write_word(id, to_f88(values.flow_setpoint_c));
        case data_id::kMasterConfiguration:
            return write_word(id, values.master_id);
        case data_id::kCoolingLevel:
            history.cooling_level_sent = values.cooling_level_percent;
            return write_word(id, from_high_byte(values.cooling_level_percent));
        case data_id::kMaxModulation:
            if (count_max_modulation) {
                ++history.max_modulation_sent;
            }
            return write_word(id, from_high_byte(values.max_modulation_percent));
        case data_id::kRoomSetpoint:
            return write_word(id, to_f88(values.room_target_c));
        case data_id::kRoomTemperature:
            return write_word(id, to_f88(values.room_filtered_c));
        case data_id::kDhwSetpoint:
            return write_or_read_word(id, values.dhw_setpoint_c);
        case data_id::kMaxChSetpoint:
            return write_or_read_word(id, values.max_ch_setpoint_c);
        case data_id::kMasterProtocolVersion:
            return write_word(id, kProtocolVersion);
        case data_id::kMasterProduct:
            return write_word(id, kProductVersion);
        default:
            return read_word(id);
    }
}

}  // namespace ot3::link
