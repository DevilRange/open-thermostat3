// Frames, receiver and messages of the UART link to the STM32.
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <vector>

#include "ot3/stm_frame.h"
#include "ot3/stm_messages.h"
#include "ot3/stm_receiver.h"

namespace ot3::link {
namespace {

using Bytes = std::vector<std::uint8_t>;

/// ID, payload and checksum as a frame.
Bytes frame_of(std::initializer_list<std::uint8_t> content) {
    Bytes bytes = {kFrameStart};
    for (const std::uint8_t byte : content) {
        bytes.push_back(byte >> 4U);
        bytes.push_back(byte & 0x0FU);
    }
    bytes.push_back(kFrameStop);
    return bytes;
}

/// A frame of equal nibbles.
Bytes frame_of_nibbles(std::size_t count, std::uint8_t nibble) {
    Bytes bytes(count + 2, nibble);
    bytes.front() = kFrameStart;
    bytes.back() = kFrameStop;
    return bytes;
}

/// Feeds the bytes. Returns the last frame that came out, with its payload copied.
struct Received {
    int count = 0;
    std::uint8_t id = 0;
    Bytes payload;
};
Received feed(FrameReceiver& receiver, const Bytes& bytes) {
    Received result;
    for (const std::uint8_t byte : bytes) {
        const std::optional<ReceivedFrame> frame = receiver.push(byte);
        if (frame.has_value()) {
            ++result.count;
            result.id = frame->id;
            result.payload.assign(frame->payload.begin(), frame->payload.end());
        }
    }
    return result;
}

TEST_CASE("frames to the STM32") {
    const OutgoingFrame status = encode_status_request();
    CHECK(Bytes(status.bytes().begin(), status.bytes().end()) == Bytes{0xA0, 0, 1, 0, 0, 0, 0, 0, 0, 0x60});
    const OutgoingFrame request = encode_opentherm_request(0x1001'2800);
    CHECK(Bytes(request.bytes().begin(), request.bytes().end()) ==
          Bytes{0xA0, 0, 4, 0, 0, 2, 8, 0, 1, 1, 0, 0, 0, 0, 0, 0x60});
}

TEST_CASE("a frame is received, with noise around it") {
    FrameReceiver receiver;
    Bytes bytes = {0x00, 0x0F, 0x60, 0xFF};
    const Bytes frame = frame_of({5, 0x11, 0x22, 0, 0});
    bytes.insert(bytes.end(), frame.begin(), frame.end());
    bytes.push_back(0x60);
    const Received received = feed(receiver, bytes);
    CHECK(received.count == 1);
    CHECK(received.id == 5);
    CHECK(received.payload == Bytes{0x11, 0x22});
}

TEST_CASE("a second start byte right after the first does not matter") {
    FrameReceiver receiver;
    CHECK(feed(receiver, {kFrameStart}).count == 0);
    CHECK(feed(receiver, frame_of({5, 1, 0, 0})).count == 1);
}

TEST_CASE("frames that are too short or have an odd number of nibbles are dropped") {
    FrameReceiver receiver;
    CHECK(feed(receiver, frame_of({})).count == 0);
    CHECK(feed(receiver, frame_of({5, 0, 0})).count == 0);
    CHECK(feed(receiver, {kFrameStart, 0, 5, 0, 1, 0, 0, 0, 0, 0, kFrameStop}).count == 0);
    CHECK(feed(receiver, frame_of({5, 1, 0, 0})).count == 1);
}

TEST_CASE("a bad byte drops the frame, also a start byte in its middle") {
    FrameReceiver receiver;
    CHECK(feed(receiver, {kFrameStart, 0, 5, 0x10, 0, 1, 0, 0, 0, 0, kFrameStop}).count == 0);
    CHECK(feed(receiver, {kFrameStart, 0}).count == 0);
    CHECK(feed(receiver, frame_of({5, 1, 0, 0})).count == 0);
    CHECK(feed(receiver, frame_of({5, 1, 0, 0})).count == 1);
}

TEST_CASE("the longest frame fits, one more nibble does not") {
    FrameReceiver receiver;
    const Received received = feed(receiver, frame_of_nibbles(FrameReceiver::kMaxNibbles, 0x01));
    CHECK(received.count == 1);
    CHECK(received.payload.size() == (FrameReceiver::kMaxNibbles / 2) - 3);
    CHECK(feed(receiver, frame_of_nibbles(FrameReceiver::kMaxNibbles + 1, 0x01)).count == 0);
}

TEST_CASE("a stream is swallowed up to its stop byte") {
    FrameReceiver receiver;
    Bytes stream = frame_of_nibbles(1002, 0x0A);
    stream[1] = 6;
    stream[2] = 4;
    CHECK(feed(receiver, stream).count == 0);
    CHECK(feed(receiver, frame_of({5, 1, 0, 0})).count == 1);
}

TEST_CASE("a stream with the bytes of a frame in it is still no frame") {
    FrameReceiver receiver;
    CHECK(feed(receiver, frame_of({0x64, 5, 0x00, 0x28, 0x19, 0x40, 1, 0, 0})).count == 0);
    CHECK(feed(receiver, frame_of({5, 1, 0, 0})).count == 1);
}

ReceivedFrame received_frame(std::uint8_t id, const Bytes& payload) {
    return {.id = id, .payload = payload};
}

TEST_CASE("an answer of the boiler is decoded") {
    const Bytes payload = {0x00, 0x28, 0x19, 0x40, answer_status::kSuccess};
    const std::optional<OpenThermAnswer> answer = decode_opentherm_answer(received_frame(5, payload));
    REQUIRE(answer.has_value());
    CHECK(answer->word == 0x4019'2800);
    CHECK(answer->status == answer_status::kSuccess);
}

TEST_CASE("a sensor report is decoded") {
    const Bytes payload = {9, 9, 9, 9, 0x00, 0x00, 0xAC, 0x41, 0x34, 0x12};
    const std::optional<SensorReport> report = decode_sensor_report(received_frame(3, payload));
    REQUIRE(report.has_value());
    CHECK(report->temperature_c == 21.5F);
    CHECK(report->light == 0x1234);
}

TEST_CASE("messages with another ID or size are refused") {
    const Bytes ten(10, 0);
    const Bytes seven(7, 0);
    const Bytes five(5, 0);
    CHECK_FALSE(decode_opentherm_answer(received_frame(4, five)).has_value());
    CHECK_FALSE(decode_opentherm_answer(received_frame(5, seven)).has_value());
    CHECK_FALSE(decode_sensor_report(received_frame(2, ten)).has_value());
    CHECK_FALSE(decode_sensor_report(received_frame(3, seven)).has_value());
    const Bytes six(6, 0);
    const Bytes eight(8, 0);
    CHECK(decode_chip_status(received_frame(2, seven)).has_value());
    for (const Bytes& wrong : {Bytes{}, six, eight, ten}) {
        CHECK_FALSE(decode_chip_status(received_frame(2, wrong)).has_value());
    }
    CHECK_FALSE(decode_chip_status(received_frame(3, seven)).has_value());
}

TEST_CASE("F15: what the STM32 says about itself is decoded in the order of the open component") {
    const Bytes payload = {0x03, 0x12, 0xFF, 0x78, 0x56, 0x34, 0x92};
    const std::optional<ChipStatus> status = decode_chip_status(received_frame(2, payload));
    REQUIRE(status.has_value());
    CHECK(status->cpu_version == 3);
    CHECK(status->program_version == 0x12);
    CHECK(status->board_revision == 0xFF);
    CHECK(status->uptime == 0x9234'5678);
}

}  // namespace
}  // namespace ot3::link
