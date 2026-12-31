#include "ot3/stm_messages.h"

#include <bit>
#include <cstddef>
#include <span>

#include "ot3/stm_frame.h"

namespace ot3::link {

namespace {

constexpr unsigned kByteBits = 8;

// Layout of the payloads (spec 02, 4.2).
constexpr std::size_t kStatusAnswerSize = 7;
constexpr std::size_t kStatusUptimeAt = 3;
constexpr std::size_t kSensorReportSize = 10;
constexpr std::size_t kSensorTemperatureAt = 4;  // after the boiler status, which is not used
constexpr std::size_t kSensorLightAt = 8;
constexpr std::size_t kOpenThermAnswerSize = 5;
constexpr std::size_t kAnswerStatusAt = 4;

bool is_message(const ReceivedFrame& frame, StmMessageId id, std::size_t size) {
    return frame.id == static_cast<std::uint8_t>(id) && frame.payload.size() == size;
}

std::uint32_t read_little_endian(std::span<const std::uint8_t> bytes) {
    std::uint32_t value = 0;
    unsigned shift = 0;
    for (const std::uint8_t byte : bytes) {
        value |= std::uint32_t{byte} << shift;
        shift += kByteBits;
    }
    return value;
}

}  // namespace

std::optional<OpenThermAnswer> decode_opentherm_answer(const ReceivedFrame& frame) {
    if (!is_message(frame, StmMessageId::OpenThermAnswer, kOpenThermAnswerSize)) {
        return std::nullopt;
    }
    return OpenThermAnswer{
        .word = read_little_endian(frame.payload.first(kAnswerStatusAt)),
        .status = frame.payload[kAnswerStatusAt],
    };
}

std::optional<SensorReport> decode_sensor_report(const ReceivedFrame& frame) {
    static_assert(sizeof(float) == sizeof(std::uint32_t));
    if (!is_message(frame, StmMessageId::SensorReport, kSensorReportSize)) {
        return std::nullopt;
    }
    const std::uint32_t temperature_bits =
        read_little_endian(frame.payload.subspan(kSensorTemperatureAt, sizeof(float)));
    const std::uint32_t light = read_little_endian(frame.payload.subspan(kSensorLightAt));
    return SensorReport{
        .temperature_c = std::bit_cast<float>(temperature_bits),
        .light = static_cast<std::uint16_t>(light),
    };
}

std::optional<ChipStatus> decode_chip_status(const ReceivedFrame& frame) {
    if (!is_message(frame, StmMessageId::StatusAnswer, kStatusAnswerSize)) {
        return std::nullopt;
    }
    return ChipStatus{
        .cpu_version = frame.payload[0],
        .program_version = frame.payload[1],
        .board_revision = frame.payload[2],
        .uptime = read_little_endian(frame.payload.subspan(kStatusUptimeAt)),
    };
}

}  // namespace ot3::link
