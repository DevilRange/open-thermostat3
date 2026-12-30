#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <vector>

#include "boiler_part.h"
#include "ot3/board/time.h"
#include "ot3/ot_frame.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace ot3::device_test {

/// The boiler part of the application, started at 0 as the task of a unit, with a boiler that answers every word at
/// once. Its time is that of the test, not of the simulated kernel.
class BoilerBench {
public:
    /// What the boiler answers to a read. It repeats the value it was asked with if there is no entry here.
    using Values = std::map<std::uint8_t, std::uint16_t>;

    /// `kernel_ms`: for a test that uses catch_up().
    static void run(const link::CapabilityRecord& stored, const std::function<void(BoilerBench&)>& body,
                    std::uint32_t kernel_ms = 1'000) {
        sim::Trace trace;
        sim::Kernel kernel(trace);
        const sim::Board board(kernel);
        bool finished = false;
        kernel.start_main([&] {
            BoilerBench bench;
            bench.part.start(0, stored);
            body(bench);
            finished = true;
            kernel.end_task();
        });
        kernel.run_until(kernel_ms);
        CHECK(finished);
    }

    /// Runs passes until `end_ms` and gives back the words for the boiler.
    std::vector<std::uint32_t> work_until(std::uint32_t end_ms) {
        std::vector<std::uint32_t> words;
        while (now_ms < end_ms) {
            const app::BoilerWork::Pass pass = part.pass(now_ms);
            if (pass.send) {
                words.push_back(pass.word);
                if (!is_silent) {
                    answer(pass.word);
                }
            }
            REQUIRE(pass.sleep_ms > 0);
            now_ms += pass.sleep_ms;
        }
        return words;
    }

    /// Brings the simulated kernel to the time of the test, for what asks it for the time.
    void catch_up() const { board::wait_ms(now_ms - board::now_ms()); }

    app::BoilerPart part;
    std::uint32_t now_ms = 0;
    Values values;
    bool is_silent = false;                 ///< it does not answer at all
    std::set<std::uint8_t> unknown = {27};  ///< data IDs that the boiler does not know; 27 is the outside temperature

private:
    BoilerBench() = default;

    void answer(std::uint32_t question) {
        using link::MessageType;
        const link::Frame asked = link::parse_word(question);
        const bool is_write = asked.type == MessageType::WriteData;
        const MessageType known = is_write ? MessageType::WriteAck : MessageType::ReadAck;
        const MessageType type = unknown.contains(asked.data_id) ? MessageType::UnknownDataId : known;
        const auto value = values.find(asked.data_id);
        const std::uint32_t data = is_write || value == values.end() ? asked.data : value->second;
        std::uint32_t word =
            (static_cast<std::uint32_t>(type) << 28U) | (static_cast<std::uint32_t>(asked.data_id) << 16U) | data;
        if (!link::has_good_parity(word)) {
            word |= 0x80000000U;
        }
        part.take_answer(now_ms, {.word = word, .status = link::answer_status::kSuccess});
    }
};

}  // namespace ot3::device_test
