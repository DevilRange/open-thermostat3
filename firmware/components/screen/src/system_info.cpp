#include "ot3/screen/system_info.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "texts.h"

namespace ot3::screen {
namespace {

void append_signed(LineText& text, std::int32_t value) {
    if (value < 0) {
        text.append("-");
    }
    text.append_whole(static_cast<std::uint32_t>(value < 0 ? -value : value));
}

// B89: in the original the number is not printed but cuts off as many letters at the start. Above 18 it shows whatever
// lies behind the text in its memory; without the correction nothing is shown here.
void append_packet_loss(LineText& text, std::uint8_t percent, const Corrections& corrections) {
    if (corrections.packet_loss_shown) {
        text.append(texts::kPacketLoss).append_whole(percent).append(texts::kPercent);
        return;
    }
    text.append(texts::kPacketLoss.substr(std::min<std::size_t>(percent, texts::kPacketLoss.size())));
}

void append_bluetooth(LineText& text, const BluetoothSensorView& sensor, const Corrections& corrections) {
    text.append(texts::kSignal);
    append_signed(text, sensor.signal_dbm);
    text.append(texts::kBattery).append_whole(sensor.battery_mv).append(texts::kMillivolts);
    text.append_whole(sensor.battery_percent).append(texts::kPercent);
    append_packet_loss(text, sensor.packet_loss_percent, corrections);
}

void append_next_point(LineText& text, const NextPointView& next) {
    text.append(texts::kNextPoint);
    switch (next.state) {
        case NextPointState::Unknown:
            text.append(texts::kPointUnknown);
            break;
        case NextPointState::None:
            text.append(texts::kNoPoint);
            break;
        case NextPointState::Unusable:
            text.append(texts::kPointUnusable);
            break;
        case NextPointState::Known:
            text.append_decimal(next.temperature_c, 1).append(texts::kDegreesOn);
            text.append(texts::kDayNames.at(static_cast<std::size_t>(next.day)))
                .append(texts::kComma)
                .append(next.time);
            break;
    }
}

}  // namespace

LineText system_info(const View& view, const Corrections& corrections) {
    LineText text;
    text.append(texts::kFirmwareVersion).append(view.system.firmware_version);
    text.append(texts::kUpTime).append_whole(view.system.uptime_s);
    if (view.room_sensor.source == SensorSource::Bluetooth) {
        append_bluetooth(text, view.system.bluetooth_sensor, corrections);
    }
    text.append(texts::kTime).append(view.system.local_time.empty() ? texts::kUnknownTime : view.system.local_time);
    text.append(view.schedule.is_on ? texts::kScheduleEnabled : texts::kScheduleDisabled);
    if (view.schedule.is_on) {
        append_next_point(text, view.system.next_point);
    }
    return text;
}

}  // namespace ot3::screen
