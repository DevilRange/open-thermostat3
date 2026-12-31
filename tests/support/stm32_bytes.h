#pragma once

#include <bit>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include "ot3/stm_frame.h"

namespace ot3::test {

/// What the STM32 puts on the UART (spec 02, 4.2).
class Stm32Bytes {
public:
    /// The boiler's word, or with another status the notice that there was none.
    static std::vector<std::uint8_t> answer(std::uint32_t word, std::uint8_t status) {
        Stm32Bytes frame(link::StmMessageId::OpenThermAnswer);
        frame.append(word, 4);
        frame.append(status, 1);
        return frame.finish();
    }
    /// The report of the external sensor.
    static std::vector<std::uint8_t> sensor_report(float temperature_c, std::uint16_t light) {
        Stm32Bytes frame(link::StmMessageId::SensorReport);
        frame.append(0, 4);
        frame.append(std::bit_cast<std::uint32_t>(temperature_c), 4);
        frame.append(light, 2);
        return frame.finish();
    }
    /// The answer to the status request.
    static std::vector<std::uint8_t> status(std::uint8_t program_version, std::uint32_t uptime) {
        Stm32Bytes frame(link::StmMessageId::StatusAnswer);
        frame.append(1, 1);
        frame.append(program_version, 1);
        frame.append(1, 1);
        frame.append(uptime, 4);
        return frame.finish();
    }

private:
    explicit Stm32Bytes(link::StmMessageId id) : bytes_{link::kFrameStart} { append(static_cast<std::uint8_t>(id), 1); }

    /// Little endian, two nibbles for each byte.
    void append(std::uint32_t value, int size) {
        for (int i = 0; i < size; ++i, value >>= 8U) {
            bytes_.push_back(static_cast<std::uint8_t>(value >> 4U & 0xFU));
            bytes_.push_back(static_cast<std::uint8_t>(value & 0xFU));
        }
    }
    std::vector<std::uint8_t> finish() {
        append(0, static_cast<int>(link::kChecksumBytes));
        bytes_.push_back(link::kFrameStop);
        return bytes_;
    }

    std::vector<std::uint8_t> bytes_;
};

}  // namespace ot3::test
