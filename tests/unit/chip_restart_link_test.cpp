// F13 together with the link and the control: a chip that hangs until it gets its pulse, with heating and a boost of
// the hot water, over the wrap of the counter.
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>

#include "boiler_side_task.h"
#include "ot3/chip_restart.h"
#include "ot3/elapsed.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace ot3 {
namespace {

using link::Frame;
using link::MessageType;

constexpr std::uint32_t kStepMs = 100;
constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kMinuteMs = 60 * kSecondMs;

/// The two tasks of the application, a chip and a boiler.
struct Unit {
    Unit() {
        task.now_ms = kStartMs;
        task.orders.hot_water.setpoint_c = 50.0F;
        task.side.start_boost(kStartMs, 60, 60.0F);
    }

    void run(std::uint32_t duration_ms) {
        for (std::uint32_t ran_ms = 0; ran_ms < duration_ms; ran_ms += kStepMs) {
            main_loop();
            if (has_elapsed(task.now_ms, passed_ms, sleep_ms)) {
                passed_ms = task.now_ms;
                const link::PassResult result = task.pass(0).link;
                sleep_ms = result.sleep_ms;
                if (result.sent.has_value()) {
                    ++words;
                    open_word = link::parse_word(result.sent->word);
                    note(*open_word);
                }
            }
            task.now_ms += kStepMs;
        }
    }

    /// Reads what the chip has sent, then looks after the chip.
    void main_loop() {
        const bool is_starting = restarted && !has_elapsed(task.now_ms, restarted_ms, kChipStartMs);
        if (open_word.has_value() && !hangs && !is_starting) {
            constexpr std::uint16_t kAllMayBeWritten = 0x0303;
            const bool is_write = open_word->type == MessageType::WriteData;
            const MessageType type = is_write ? MessageType::WriteAck : MessageType::ReadAck;
            const bool asks_for_rights = open_word->data_id == link::data_id::kRemoteParameters;
            const std::uint16_t data = asks_for_rights ? kAllMayBeWritten : open_word->data;
            const link::OpenThermAnswer answer{.word = test::boiler_word(type, open_word->data_id, data),
                                               .status = link::answer_status::kSuccess};
            (void)task.side.take_answer(task.now_ms, answer);
            chip.on_answer(answer);
            answered_ms = task.now_ms;
        }
        open_word.reset();
        if (chip.pass({.now_ms = task.now_ms, .words_sent = words, .updating = false}).has_value()) {
            chip.on_restarted();
            restarted = true;
            restarted_ms = task.now_ms;
            hangs = !pulse_helps;
        }
    }

    void note(const Frame& word) {
        if (word.data_id == link::data_id::kStatus) {
            asks_for_heat = (link::high_byte(word.data) & 1U) != 0;
        } else if (word.data_id == link::data_id::kDhwSetpoint && word.type == MessageType::WriteData) {
            hot_water_c = link::high_byte(word.data);
        }
    }

    static constexpr std::uint32_t kStartMs = 0U - 3 * kMinuteMs;
    static constexpr std::uint32_t kChipStartMs = 1700;  ///< pulse, then the start of its program

    test::Task task;
    link::ChipRestart chip{{.if_silent = true, .if_boiler_not_heard = true}, kStartMs};
    bool hangs = false;
    bool pulse_helps = true;
    bool restarted = false;
    std::uint32_t restarted_ms = 0;
    std::uint32_t passed_ms = kStartMs;
    std::uint32_t sleep_ms = 0;
    std::uint32_t words = 0;
    std::uint32_t answered_ms = 0;
    std::optional<Frame> open_word;
    bool asks_for_heat = false;
    int hot_water_c = 0;
};

TEST_CASE("F13: a pulse brings heating and the boost of the hot water back, over the wrap of the counter") {
    Unit unit;
    unit.run(2 * kMinuteMs);
    CHECK(unit.asks_for_heat);
    CHECK(unit.hot_water_c == 60);

    unit.hangs = true;
    unit.run(85 * kSecondMs);
    CHECK_FALSE(unit.asks_for_heat);  // before the pulse the boiler was told to stop, in case it still hears us
    CHECK(unit.chip.restarts_since_start() == 0);
    unit.hot_water_c = 0;
    unit.run(3 * kMinuteMs);
    CHECK(unit.chip.restarts_since_start() == 1);
    CHECK(unit.asks_for_heat);
    CHECK(unit.hot_water_c == 60);
    CHECK_FALSE(unit.chip.chip_is_silent());
}

TEST_CASE("F13: after the pulse the first answer comes within 4 seconds") {
    Unit unit;
    unit.run(kMinuteMs);
    unit.hangs = true;
    while (!unit.restarted) {
        unit.run(kStepMs);
    }
    unit.run(4 * kSecondMs);
    CHECK(elapsed_ms(unit.answered_ms, unit.restarted_ms) <= 4 * kSecondMs);
}

TEST_CASE("F13: a chip that no pulse helps leaves the boiler without a request for heat") {
    Unit unit;
    unit.run(kMinuteMs);
    unit.hangs = true;
    unit.pulse_helps = false;
    unit.run(2 * kMinuteMs);
    for (int i = 0; i < 24 * 60; ++i) {
        unit.run(kMinuteMs);
        CHECK_FALSE(unit.asks_for_heat);
    }
    CHECK(unit.chip.chip_is_silent());
    CHECK(unit.chip.restarts_in_a_row() == 145);  // after 90 s, then every 10 minutes
}

}  // namespace
}  // namespace ot3
