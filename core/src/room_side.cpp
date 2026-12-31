#include "ot3/room_side.h"

namespace ot3 {

std::optional<link::OpenThermAnswer> RoomSide::take_byte(std::uint32_t now_ms, std::uint8_t byte) {
    const std::optional<link::ReceivedFrame> frame = receiver_.push(byte);
    if (!frame.has_value()) {
        return std::nullopt;
    }
    if (const std::optional<link::SensorReport> report = link::decode_sensor_report(*frame)) {
        sensors_.external().report(now_ms, report->temperature_c);
        light_ = report->light;
    }
    if (const std::optional<link::ChipStatus> status = link::decode_chip_status(*frame)) {
        chip_status_ = status;
    }
    return link::decode_opentherm_answer(*frame);
}

}  // namespace ot3
