// Vectors of specs/vectors/02-link.json: bytes between the ESP32 and the STM32. Not covered: "startup" (driver calls,
// firmware/) and "update_without_answer" (update of the STM32, not part of the link core).
#include <doctest/doctest.h>

#include <cmath>
#include <optional>

#include "original_behaviour.h"
#include "ot3/room_side.h"
#include "ot3/sensor_rules.h"
#include "ot3/stm_frame.h"
#include "ot3/stm_messages.h"
#include "ot3/stm_receiver.h"
#include "ot3/stm_rx_lock.h"
#include "vectors.h"

namespace ot3::test {
namespace {

/// What the receiver hands on, written like the vectors: [kind, word, status] or [kind].
struct Delivery {
    std::string kind;
    std::uint32_t word = 0;
    std::uint8_t status = 0;
    bool operator==(const Delivery&) const = default;
};

std::vector<std::uint8_t> joined_bytes(const json::Value& hex) {
    if (hex.type() != json::Value::Type::Array) {
        return bytes_of(hex.text());
    }
    std::vector<std::uint8_t> result;
    for (const json::Value& part : hex.items()) {
        const std::vector<std::uint8_t> bytes = bytes_of(part.text());
        result.insert(result.end(), bytes.begin(), bytes.end());
    }
    return result;
}

std::optional<Delivery> to_delivery(const link::ReceivedFrame& frame) {
    if (const auto answer = link::decode_opentherm_answer(frame)) {
        return Delivery{.kind = "opentherm response", .word = answer->word, .status = answer->status};
    }
    if (link::decode_chip_status(frame).has_value()) {
        return Delivery{.kind = "status response"};
    }
    return std::nullopt;
}

std::vector<Delivery> expected_deliveries(const json::Value& rows) {
    std::vector<Delivery> result;
    for (const json::Value& row : rows.items()) {
        const bool has_word = row.size() > 1;
        result.push_back({.kind = row[0].text(),
                          .word = has_word ? hexadecimal(row[1].text()) : 0,
                          .status = has_word ? row[2].integer<std::uint8_t>() : std::uint8_t{0}});
    }
    return result;
}

TEST_CASE("02-link encode") {
    const json::Value vectors = load_vectors("02-link.json");
    REQUIRE(vectors["encode"].size() == 14);
    for (const json::Value& row : vectors["encode"].items()) {
        const link::OutgoingFrame frame = row["message"].text() == "status request"
                                              ? link::encode_status_request()
                                              : link::encode_opentherm_request(hexadecimal(row["word"].text()));
        const std::vector<std::uint8_t> bytes(frame.bytes().begin(), frame.bytes().end());
        CHECK_MESSAGE(bytes == bytes_of(row["hex"].text()), row["hex"].text());
    }
}

TEST_CASE("02-link decode") {
    const json::Value vectors = load_vectors("02-link.json");
    REQUIRE(vectors["decode"].size() == 47);
    for (const json::Value& row : vectors["decode"].items()) {
        CAPTURE(row["name"].text());
        link::FrameReceiver receiver;
        std::vector<Delivery> deliveries;
        for (const std::uint8_t byte : joined_bytes(row["hex"])) {
            const std::optional<link::ReceivedFrame> frame = receiver.push(byte);
            const std::optional<Delivery> delivery = frame ? to_delivery(*frame) : std::nullopt;
            if (delivery.has_value()) {
                deliveries.push_back(*delivery);
            }
        }
        CHECK(deliveries == expected_deliveries(row["delivers"]));
    }
}

/// The setting for this offset. It cannot hold those that the vectors have refused, so its largest value, which is
/// refused too, stands for them.
std::int8_t offset_steps(float offset_k) {
    constexpr float kStepsPerKelvin = 20.0F;
    constexpr float kLargest = 127.0F;
    const float steps = std::round(offset_k * kStepsPerKelvin);
    return static_cast<std::int8_t>(std::fabs(steps) <= kLargest ? steps : kLargest);
}

TEST_CASE("02-link sensor") {
    const json::Value vectors = load_vectors("02-link.json");
    REQUIRE(vectors["sensor"].size() == 8);
    for (const json::Value& row : vectors["sensor"].items()) {
        CAPTURE(row["name"].text());
        RoomSide side(as_the_original());
        control::ExternalSensor& sensor = side.sensors().external();
        const std::optional<float> offset_k = control::offset_from_steps(offset_steps(single_or_nan(row["offset"])));
        CHECK(offset_k.has_value() == (row["name"].text().find("refused") == std::string::npos));
        if (offset_k.has_value()) {
            sensor.set_offset(*offset_k);
        }
        for (const json::Value& step : row["steps"].items()) {
            for (const std::uint8_t byte : bytes_of(step["hex"].text())) {
                CHECK_FALSE(side.take_byte(1000, byte).has_value());
            }
            CHECK(sensor.reading().good == flag_of(step["valid"]));
            CHECK(static_cast<double>(sensor.reading().value_c) == number_or_nan(step["temperature"]));
            CHECK(side.light() == step["light"].integer<std::uint16_t>());
        }
    }
}

std::vector<link::LockAction> run_lock_step(link::ReceiveLock& lock, std::uint32_t now_ms, const std::string& event) {
    if (event == "edge") {
        return {lock.on_falling_edge(now_ms)};
    }
    if (event == "loop") {
        return {lock.on_loop(now_ms)};
    }
    std::vector<link::LockAction> actions;
    for (const std::uint8_t byte : bytes_of(event)) {
        if (byte == link::kFrameStop) {
            actions.push_back(lock.on_stop_byte());
        }
    }
    return actions;
}

TEST_CASE("02-link rx_lock") {
    const json::Value vectors = load_vectors("02-link.json");
    REQUIRE(vectors["rx_lock"].size() == 3);
    for (const json::Value& row : vectors["rx_lock"].items()) {
        CAPTURE(row["name"].text());
        link::ReceiveLock lock(false);
        for (const json::Value& step : row["steps"].items()) {
            const auto now_ms = step[0].integer<std::uint32_t>();
            std::vector<std::string> actions;
            for (const link::LockAction action : run_lock_step(lock, now_ms, step[1].text())) {
                if (action != link::LockAction::None) {
                    actions.emplace_back(action == link::LockAction::Take ? "lock+1 stm32-rx" : "lock-1 stm32-rx");
                }
            }
            std::vector<std::string> expected;
            for (std::size_t i = 2; i < step.size(); ++i) {
                expected.push_back(step[i].text());
            }
            CAPTURE(now_ms);
            CHECK(actions == expected);
        }
    }
}

}  // namespace
}  // namespace ot3::test
