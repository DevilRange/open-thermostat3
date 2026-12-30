#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "boiler.h"
#include "scenario.h"
#include "uart_frame.h"

namespace ot3::sim {

/// What is wrong with the two wires to the boiler; the values of the knob `line`.
enum class LineFault : std::uint8_t {
    None,
    Cut,
    NoWayBack,  ///< the boiler hears the thermostat, but its answers get lost
    Noisy,      ///< flipped bits, missing answers, damaged UART frames
};

/// The chip between the thermostat and the boiler (spec 02, 4.2): forwards words, reports time-outs and the external
/// sensor.
class Stm32 {
public:
    explicit Stm32(std::uint64_t seed) : seed_(seed) {}

    /// Bytes from the thermostat. The boiler hears a word at once; its answer comes later.
    void take(std::span<const std::uint8_t> bytes, std::int64_t now_ms, Boiler& boiler, const Knobs& knobs,
              double outside_c);
    /// The words that take() has found, for the rules.
    [[nodiscard]] const std::vector<std::uint32_t>& words() const { return words_; }
    void forget_words() { words_.clear(); }

    void report_sensor(std::vector<std::uint8_t>& to_thermostat, float temperature_c) const;

    /// Appends the answer that is due, if any, and returns the boiler's word in it, or 0.
    std::uint32_t deliver(std::int64_t now_ms, std::vector<std::uint8_t>& to_thermostat);

    /// A power cut.
    void reset();

private:
    struct Answer {
        std::int64_t due_ms = 0;
        std::uint32_t word = 0;
        std::uint8_t status = 0;
        bool damaged = false;  ///< one byte of the frame is missing
    };

    void forward(std::uint32_t word, std::int64_t now_ms, Boiler& boiler, const Knobs& knobs, double outside_c);
    [[nodiscard]] Answer disturbed(Answer answer, std::int64_t now_ms) const;

    std::uint64_t seed_;
    FrameReader reader_;
    std::vector<std::uint32_t> words_;
    std::vector<Answer> answers_;
};

}  // namespace ot3::sim
