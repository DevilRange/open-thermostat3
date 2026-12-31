// Any bytes from the UART: receiver, decoders, external sensor, and the link behind them.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/ot_link.h"
#include "ot3/room_side.h"
#include "ot3/stm_messages.h"
#include "ot3/stm_receiver.h"

namespace {

using ot3::test::Accepted;
using ot3::test::require;

Accepted answer_received("answer of the boiler received");
Accepted report_received("report of the wired sensor received");
Accepted status_received("status of the STM32 received");

void check_sensor(const ot3::control::SensorReading& reading) {
    constexpr float kLowestC = -55.0F - 6.3F;
    constexpr float kHighestC = 125.0F + 6.3F;
    require(!reading.good || (reading.value_c >= kLowestC && reading.value_c <= kHighestC));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    ot3::link::FrameReceiver receiver;
    ot3::RoomSide side({});
    ot3::link::OpenThermLink link = ot3::link::make_link(0);
    side.sensors().external().set_offset(6.3F);
    std::uint32_t now_ms = 0;
    for (const std::uint8_t byte : std::span(data, size)) {
        ++now_ms;
        const std::optional<ot3::link::ReceivedFrame> frame = receiver.push(byte);
        const std::optional<ot3::link::OpenThermAnswer> passed_on = side.take_byte(now_ms, byte);
        require(!passed_on.has_value() || frame.has_value());
        if (!frame.has_value()) {
            continue;
        }
        require(!frame->payload.empty() && frame->payload.size() < ot3::link::FrameReceiver::kMaxNibbles / 2);
        const auto answer = ot3::link::decode_opentherm_answer(*frame);
        const auto report = ot3::link::decode_sensor_report(*frame);
        const auto status = ot3::link::decode_chip_status(*frame);
        require(int{answer.has_value()} + int{report.has_value()} + int{status.has_value()} <= 1);
        require(passed_on.has_value() == answer.has_value());
        answer_received.count_if(answer.has_value());
        report_received.count_if(report.has_value());
        status_received.count_if(status.has_value());
        if (answer.has_value()) {
            (void)ot3::link::handle_answer(link, now_ms, *answer);
        }
        require(!status.has_value() || side.chip_status().has_value());
        if (report.has_value()) {
            require(side.light() == report->light);
            check_sensor(side.sensors().external().reading());
        }
    }
    return 0;
}
