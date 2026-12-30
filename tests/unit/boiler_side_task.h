#pragma once

#include <doctest/doctest.h>

#include <cstdint>

#include "../ot_boiler_word.h"
#include "control_rig.h"
#include "ot3/boiler_side.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace ot3::test {

/// A boiler side in a cold room, with a boiler that answers whatever the test says.
struct Task {
    static constexpr std::uint32_t kSetupMs = 5000;

    explicit Task(const Deviations& deviations = {}, const link::CapabilityRecord& stored = {})
        : side(deviations, kSetupMs, stored) {
        orders.revision = 1;
        orders.room = {.raw_c = 20.0F, .valid = true, .ready = true, .failed = false};
        orders.outside_c = 5.0F;
        orders.curve_outside.value_c = 5.0F;
        orders.heating.mode = control::HeatingMode::Heat;
    }

    void change_settings() { ++orders.revision; }
    BoilerSide::PassResult pass(std::uint32_t step_ms = 1000) {
        now_ms += step_ms;
        return side.pass(now_ms, orders, time, hybrid);
    }
    BoilerSide::IntegralResult integral_pass(std::uint32_t unix_time_s, float rtc_copy = 0.0F) {
        return side.integral_pass({.now_ms = now_ms, .unix_time_s = unix_time_s, .network = true}, rtc_copy, hybrid);
    }
    link::AnswerResult answer(link::MessageType type, std::uint8_t id, std::uint16_t data) {
        return side.take_answer(now_ms, {.word = boiler_word(type, id, data), .status = link::answer_status::kSuccess});
    }
    /// The next word for an ID, with good answers to all others.
    link::Frame next_word(std::uint8_t id) {
        for (int i = 0; i < 200; ++i) {
            if (const auto sent = pass().link.sent) {
                const link::Frame frame = link::parse_word(sent->word);
                if (frame.data_id == id) {
                    return frame;
                }
            }
            (void)answer(link::MessageType::ReadAck, link::data_id::kPressure, 0);
        }
        FAIL("the ID never came");
        return {};
    }

    std::uint32_t now_ms = kSetupMs;
    control::Orders orders;
    control::LocalTime time{};
    FakeHybrid hybrid;
    BoilerSide side;
};

}  // namespace ot3::test
