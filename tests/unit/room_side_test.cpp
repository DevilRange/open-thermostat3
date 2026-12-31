#include "ot3/room_side.h"

#include <doctest/doctest.h>

#include "control_rig.h"
#include "ot3/ot_frame.h"
#include "stm32_bytes.h"

namespace ot3 {
namespace {

using test::Stm32Bytes;

/// Feeds the bytes. An answer may come only with the last one.
std::optional<link::OpenThermAnswer> receive(RoomSide& side, const std::vector<std::uint8_t>& bytes) {
    std::optional<link::OpenThermAnswer> answer;
    for (const std::uint8_t byte : bytes) {
        CHECK_FALSE(answer.has_value());
        answer = side.take_byte(1000, byte);
    }
    return answer;
}

TEST_CASE("room side: answers of the boiler are passed on") {
    RoomSide side(Deviations{});
    const std::uint32_t word = link::build_request(link::MessageType::ReadData, 25, 0x2D00);
    const auto answer = receive(side, Stm32Bytes::answer(word, link::answer_status::kTimeout));
    REQUIRE(answer.has_value());
    CHECK(answer->word == word);
    CHECK(answer->status == link::answer_status::kTimeout);
    CHECK_FALSE(side.sensors().external().reading().ready);
}

TEST_CASE("room side: reports of the external sensor stay here") {
    RoomSide side(Deviations{});
    CHECK_FALSE(side.light().has_value());
    CHECK_FALSE(receive(side, Stm32Bytes::sensor_report(20.5F, 300)).has_value());
    CHECK(side.light() == 300);
    test::FakeBuiltin builtin;
    control::ControlSettings settings;
    settings.sensors.room_source = control::RoomSource::External;
    CHECK(side.sensors().run(1000, settings, true, {}, builtin).room.raw_c == 20.5F);
}

TEST_CASE("room side: what the STM32 says about itself is kept until it is asked again, and goes to nobody") {
    RoomSide side(Deviations{});
    CHECK_FALSE(side.chip_status().has_value());
    CHECK_FALSE(receive(side, Stm32Bytes::status(3, 70'000)).has_value());
    REQUIRE(side.chip_status().has_value());
    CHECK(side.chip_status()->program_version == 3);
    CHECK(side.chip_status()->uptime == 70'000);
    CHECK_FALSE(side.light().has_value());
    CHECK_FALSE(side.sensors().external().reading().ready);
    CHECK_FALSE(receive(side, Stm32Bytes::status(4, 0)).has_value());  // the last one counts
    CHECK(side.chip_status()->program_version == 4);
    side.forget_chip_status();
    CHECK_FALSE(side.chip_status().has_value());
}

TEST_CASE("room side: other bytes do nothing") {
    RoomSide side(Deviations{});
    CHECK_FALSE(receive(side, {0x00, 0xFF, link::kFrameStart, 1, link::kFrameStop}).has_value());
    CHECK_FALSE(side.light().has_value());
}

}  // namespace
}  // namespace ot3
