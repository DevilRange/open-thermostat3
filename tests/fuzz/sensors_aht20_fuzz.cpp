// Any bytes from the built-in sensor.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/sensors_aht20.h"

namespace {

using ot3::control::RawMeasurement;
using ot3::test::Accepted;
using ot3::test::require;

Accepted measured("measurement read");

RawMeasurement check(std::span<const std::uint8_t> bytes) {
    constexpr std::uint32_t kLargestRaw = (1U << 20U) - 1;
    const RawMeasurement measurement = ot3::sensors::decode_aht20_result(bytes);
    require(measurement.status != RawMeasurement::Status::Busy);
    measured.count_if(measurement.status == RawMeasurement::Status::Done);
    require(measurement.temperature_raw <= kLargestRaw && measurement.humidity_raw <= kLargestRaw);
    require(ot3::control::builtin_humidity(measurement.humidity_raw) <= 99);
    return measurement;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> bytes(data, size);
    (void)check(bytes);
    std::array<std::uint8_t, 7> result{};
    if (bytes.size() >= result.size()) {  // the same bytes with the right checksum, to get past it
        for (std::size_t i = 0; i < result.size(); ++i) {
            result.at(i) = bytes[i];
        }
        result.back() = ot3::sensors::aht20_checksum(std::span(result).first(result.size() - 1));
        require(check(result).status == RawMeasurement::Status::Done);
    }
    return 0;
}
