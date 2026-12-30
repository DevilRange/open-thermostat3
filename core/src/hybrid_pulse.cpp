#include "ot3/hybrid_pulse.h"

#include <algorithm>

#include "ot3/hybrid_units.h"

namespace ot3::hybrid {

PulseTimes pulse_times(std::uint16_t min_burn_s, std::uint8_t max_cycles_per_h, float duty) {
    constexpr std::uint16_t kShortestBurnS = 180;  // spec 04, 4.11
    constexpr std::uint8_t kDefaultCycles = 6;
    constexpr float kSmallestShare = 0.02F;
    constexpr float kLongestInPeriods = 2.0F;

    const float burn = static_cast<float>(std::max(min_burn_s, kShortestBurnS));
    const float period =
        kSecondsPerHour / static_cast<float>(max_cycles_per_h != 0 ? max_cycles_per_h : kDefaultCycles);
    const float shortest_share = burn / period;
    // The other phase if one of them is as short as allowed and has this share of the time.
    const auto other_phase = [&](float share) {
        const float length = (burn / std::max(share, kSmallestShare)) - burn;
        return static_cast<std::uint32_t>(limited(length, period - burn, period * kLongestInPeriods));
    };
    if (duty < shortest_share) {
        return {static_cast<std::uint32_t>(burn), other_phase(duty)};
    }
    if (duty <= 1.0F - shortest_share) {
        return {static_cast<std::uint32_t>(period * duty), static_cast<std::uint32_t>(period * (1.0F - duty))};
    }
    return {other_phase(1.0F - duty), static_cast<std::uint32_t>(burn)};
}

bool LowLoadPulse::enters(std::uint32_t now_ms, float load) {
    constexpr float kLowLoad = 0.85F;  // spec 04, 4.11
    constexpr std::uint32_t kLowForMs = 300'000;
    if (!(load < kLowLoad)) {
        low_since_.clear();
        return false;
    }
    if (!low_since_.is_set()) {
        low_since_.set(now_ms);
        return false;
    }
    if (low_since_.elapsed_ms(now_ms) <= kLowForMs) {
        return false;
    }
    low_since_.clear();
    phase_start_.set(now_ms);
    ignition_.clear();
    ignition_delay_s_ = 0;
    return true;
}

Transition LowLoadPulse::step(State state, const PulseInput& input, const Settings& settings) {
    const float duty = limited(input.load, 0.0F, 1.0F);
    const float duty_percent = duty * kPercent;
    if (leaves(input.now_ms, duty)) {
        return {State::Demand, duty_percent};
    }
    const PulseTimes times = pulse_times(settings.min_burn_s, settings.max_cycles_per_h, duty);
    return {next_phase(state, input, times, settings.max_cycles_per_h), duty_percent};
}

bool LowLoadPulse::leaves(std::uint32_t now_ms, float duty) {
    constexpr float kHighLoad = 0.9F;  // spec 04, 4.11
    constexpr std::uint32_t kHighForMs = 600'000;
    if (!(duty > kHighLoad)) {
        high_since_.clear();
        return false;
    }
    if (!high_since_.is_set()) {
        high_since_.set(now_ms);
        return false;
    }
    if (high_since_.elapsed_ms(now_ms) <= kHighForMs) {
        return false;
    }
    high_since_.clear();
    return true;
}

State LowLoadPulse::next_phase(State state, const PulseInput& input, const PulseTimes& times,
                               std::uint8_t max_cycles_per_h) {
    constexpr std::uint32_t kShortestPauseS = 30;  // spec 04, 4.11
    const std::uint32_t phase_ms = phase_start_.elapsed_ms(input.now_ms);
    const std::uint32_t elapsed_s = phase_ms / kMsInSecond;
    if (state == State::PulseOn) {
        if (input.ch_burning && !ignition_.is_set()) {
            ignition_.set(input.now_ms);
        }
        // The burner lights with a delay, which is added to the on phase.
        const std::uint32_t until_ignition_s =
            ignition_.is_set() ? (phase_ms - ignition_.elapsed_ms(input.now_ms)) / kMsInSecond : elapsed_s;
        const std::uint32_t delay_s = std::min(times.on_s, until_ignition_s);
        if (elapsed_s < times.on_s + delay_s) {
            return state;
        }
        ignition_delay_s_ = static_cast<std::uint16_t>(delay_s);
    } else {
        const std::uint32_t pause_s =
            ignition_delay_s_ + kShortestPauseS < times.off_s ? times.off_s - ignition_delay_s_ : kShortestPauseS;
        if (elapsed_s < pause_s || input.starts_this_hour >= max_cycles_per_h) {
            return state;
        }
    }
    ignition_.clear();
    phase_start_.set(input.now_ms);
    return state == State::PulseOn ? State::PulseOff : State::PulseOn;
}

}  // namespace ot3::hybrid
