// The bytes of the built-in sensor, and the humidity that control::BuiltinSensor keeps from them.
#include "ot3/sensors_aht20.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <vector>

namespace ot3::sensors {
namespace {

using Status = control::RawMeasurement::Status;

/// Humidity raw 0x7E38A, temperature raw 0x5B852, with the right checksum.
std::vector<std::uint8_t> good_result(std::uint8_t status) {
    std::vector<std::uint8_t> result = {status, 0x7E, 0x38, 0xA5, 0xB8, 0x52};
    result.push_back(aht20_checksum(result));
    return result;
}

TEST_CASE("AHT20: published check values of this CRC-8") {
    const std::array<std::uint8_t, 9> digits = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(aht20_checksum(digits) == 0xF7);  // catalogue value of CRC-8/NRSC-5
    const std::array<std::uint8_t, 2> example = {0xBE, 0xEF};
    CHECK(aht20_checksum(example) == 0x92);
    CHECK(aht20_checksum({}) == 0xFF);
}

TEST_CASE("AHT20: the numbers in a result") {
    const control::RawMeasurement measurement = decode_aht20_result(good_result(0x1C));
    CHECK(measurement.status == Status::Done);
    CHECK(measurement.humidity_raw == 0x7E38A);
    CHECK(measurement.temperature_raw == 0x5B852);
}

TEST_CASE("AHT20: only the status byte before the result says busy") {
    CHECK(aht20_is_busy(0x80));
    CHECK(aht20_is_busy(0x9C));
    CHECK_FALSE(aht20_is_busy(0x7F));
    CHECK_FALSE(aht20_is_busy(0x1C));
    CHECK_FALSE(aht20_is_busy(std::nullopt));
    CHECK(decode_aht20_result(good_result(0x9C)).status == Status::Done);
}

TEST_CASE("AHT20: every flipped bit is noticed") {
    for (std::size_t bit = 0; bit < 7 * 8; ++bit) {
        std::vector<std::uint8_t> result = good_result(0x1C);
        result.at(bit / 8) ^= static_cast<std::uint8_t>(1U << (bit % 8));
        CHECK(decode_aht20_result(result).status == Status::Failed);
    }
}

TEST_CASE("AHT20: any other length is refused") {
    const std::vector<std::uint8_t> result = good_result(0x1C);
    for (std::size_t size = 0; size < result.size(); ++size) {
        CHECK(decode_aht20_result(std::span(result).first(size)).status == Status::Failed);
    }
    std::vector<std::uint8_t> longer = result;
    longer.push_back(0);
    CHECK(decode_aht20_result(longer).status == Status::Failed);
}

TEST_CASE("AHT20: zeros and ones on the bus have a wrong checksum") {
    std::array<std::uint8_t, 7> bytes{};
    CHECK(decode_aht20_result(bytes).status == Status::Failed);
    bytes.fill(0xFF);
    CHECK(decode_aht20_result(bytes).status == Status::Failed);
}

TEST_CASE("built-in sensor: humidity in whole percent") {
    CHECK(control::builtin_humidity(0) == 0);
    CHECK(control::builtin_humidity(167'772) == 15);
    CHECK(control::builtin_humidity(167'773) == 16);
    CHECK(control::builtin_humidity(0xFFFFF) == 99);
}

}  // namespace
}  // namespace ot3::sensors
