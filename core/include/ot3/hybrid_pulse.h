#pragma once

#include <cstdint>

#include "ot3/hybrid_math.h"
#include "ot3/hybrid_result.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

struct PulseTimes {
    std::uint32_t on_s;
    std::uint32_t off_s;
};

/// Lengths of the phases for a duty of 0 to 1 (spec 04, 4.11).
[[nodiscard]] PulseTimes pulse_times(std::uint16_t min_burn_s, std::uint8_t max_cycles_per_h, float duty);

struct PulseInput {
    std::uint32_t now_ms;
    float load;  ///< needed heat as a share of the lowest that the boiler gives without cycling, not limited
    bool ch_burning;
    std::uint8_t starts_this_hour;
};

struct Transition {
    State state = State::Idle;  ///< the new one
    float duty_percent = kNoValue;
};

/// Pulsing at low load: on with a high setpoint, off for a while (spec 04, 4.11).
class LowLoadPulse {
public:
    /// To be asked in state 1 and 2 without a burn. True once the load has been low for 5 minutes; an on phase then
    /// starts.
    [[nodiscard]] bool enters(std::uint32_t now_ms, float load);
    /// The next state from PulseOn or PulseOff.
    [[nodiscard]] Transition step(State state, const PulseInput& input, const Settings& settings);

private:
    [[nodiscard]] bool leaves(std::uint32_t now_ms, float duty);
    [[nodiscard]] State next_phase(State state, const PulseInput& input, const PulseTimes& times,
                                   std::uint8_t max_cycles_per_h);

    TimeMark phase_start_;
    TimeMark ignition_;
    std::uint16_t ignition_delay_s_ = 0;
    TimeMark low_since_;
    TimeMark high_since_;
};

}  // namespace ot3::hybrid
