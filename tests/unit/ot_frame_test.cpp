#include "ot3/ot_frame.h"

#include <doctest/doctest.h>

#include <initializer_list>
#include <limits>

namespace ot3::link {
namespace {

TEST_CASE("request words carry even parity") {
    CHECK(build_request(MessageType::ReadData, 3, 0) == 0x0003'0000);
    CHECK(build_request(MessageType::ReadData, 0, 0x0300) == 0x0000'0300);
    CHECK(build_request(MessageType::WriteData, 1, 0x2800) == 0x1001'2800);
    CHECK(build_request(MessageType::ReadData, 25, 0) == 0x8019'0000);
}

TEST_CASE("only read and write requests can be built") {
    CHECK(build_request(MessageType::ReadAck, 3, 0) == build_request(MessageType::ReadData, 3, 0));
    CHECK(build_request(MessageType::InvalidData, 3, 0) == build_request(MessageType::ReadData, 3, 0));
}

TEST_CASE("a word is taken apart without the parity and spare bits") {
    const Frame frame = parse_word(0xCF19'2A80);
    CHECK(frame.type == MessageType::ReadAck);
    CHECK(frame.data_id == 25);
    CHECK(frame.data == 0x2A80);
    CHECK(high_byte(frame.data) == 0x2A);
    CHECK(low_byte(frame.data) == 0x80);
}

TEST_CASE("parity") {
    CHECK(has_good_parity(0));
    CHECK(has_good_parity(0x8000'0001));
    CHECK_FALSE(has_good_parity(1));
}

TEST_CASE("only two types acknowledge") {
    CHECK(is_acknowledge(MessageType::ReadAck));
    CHECK(is_acknowledge(MessageType::WriteAck));
    CHECK_FALSE(is_acknowledge(MessageType::ReadData));
    CHECK_FALSE(is_acknowledge(MessageType::DataInvalid));
    CHECK_FALSE(is_acknowledge(MessageType::UnknownDataId));
}

TEST_CASE("f8.8 rounds halves away from zero") {
    CHECK(to_f88(40.0F) == 0x2800);
    CHECK(to_f88(0.001953125F) == 1);
    CHECK(to_f88(0.0019F) == 0);
    CHECK(to_f88(-0.001953125F) == 0xFFFF);
    CHECK(to_f88(-1.0F) == 0xFF00);
    CHECK(from_f88(0xFF00) == -1.0F);
    CHECK(from_f88(0x1580) == 21.5F);
    CHECK(from_high_byte(0x15) == 0x1500);
}

TEST_CASE("f8.8 of numbers that do not fit") {
    CHECK(to_f88(300.0F) == 0x2C00);
    CHECK(to_f88(std::numeric_limits<float>::quiet_NaN()) == 0xFFFF);
    CHECK(to_f88(std::numeric_limits<float>::infinity()) == 0xFFFF);
    CHECK(to_f88(1.0e12F) == 0xFFFF);
    CHECK(to_f88(8388608.0F) == 0xFFFF);  // 2^23
    for (const float too_small : {-8388608.0F, -1.0e12F, -std::numeric_limits<float>::infinity()}) {
        CHECK(to_f88(too_small) == 0);
    }
}

}  // namespace
}  // namespace ot3::link
