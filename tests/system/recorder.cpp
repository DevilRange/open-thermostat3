#include "recorder.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace ot3::sim {

namespace {

constexpr std::int64_t kLineMs = 10 * kSecondMs;
constexpr std::size_t kLines = 60;
constexpr std::int64_t kShortBurnMs = 8 * kMinuteMs;
constexpr std::uint64_t kFnvPrime = 0x100000001B3U;

void mix_in(std::uint64_t& fingerprint, std::uint64_t value) {
    fingerprint = (fingerprint ^ value) * kFnvPrime;
}

}  // namespace

void Summary::add(const Summary& other) {
    lowest_room_c = hours > 0.0 ? std::min(lowest_room_c, other.lowest_room_c) : other.lowest_room_c;
    highest_room_c = hours > 0.0 ? std::max(highest_room_c, other.highest_room_c) : other.highest_room_c;
    hours += other.hours;
    too_cold_kh += other.too_cold_kh;
    too_warm_kh += other.too_warm_kh;
    mode_heat_h += other.mode_heat_h;
    burns += other.burns;
    short_burns += other.short_burns;
    burn_hours += other.burn_hours;
    heating_hours += other.heating_hours;
    flow_sum_ch += other.flow_sum_ch;
    gas_kwh += other.gas_kwh;
    words += other.words;
    mix_in(fingerprint, other.fingerprint);
}

void Recorder::add_room(const Truth& truth, double hours) {
    const bool is_first = summary_.hours == 0.0;
    summary_.lowest_room_c = is_first ? truth.air_c : std::min(summary_.lowest_room_c, truth.air_c);
    summary_.highest_room_c = is_first ? truth.air_c : std::max(summary_.highest_room_c, truth.air_c);
    summary_.hours += hours;
    if (truth.settings.mode == HeatingMode::Heat) {
        const double above_k = truth.air_c - static_cast<double>(truth.settings.room_setpoint_c);
        (above_k < 0.0 ? summary_.too_cold_kh : summary_.too_warm_kh) += std::abs(above_k) * hours;
        summary_.mode_heat_h += hours;
    }
}

void Recorder::add_burner(const Truth& truth, double hours) {
    const bool burns = truth.flame && !truth.hot_water;
    if (burns) {
        summary_.burn_hours += hours;
    }
    if (burns && burning_since_ms_ < 0) {
        burning_since_ms_ = truth.now_ms;
        ++summary_.burns;
    }
    if (!burns && burning_since_ms_ >= 0) {
        summary_.short_burns += truth.now_ms - burning_since_ms_ < kShortBurnMs ? 1U : 0U;
        burning_since_ms_ = -1;
    }
}

void Recorder::add_fingerprint(const Truth& truth, const ThermostatState& state) {
    summary_.words += truth.words.size();
    for (const std::uint32_t word : truth.words) {
        mix_in(summary_.fingerprint, static_cast<std::uint64_t>(truth.now_ms));
        mix_in(summary_.fingerprint, word);
    }
    mix_in(summary_.fingerprint, std::bit_cast<std::uint32_t>(state.flow_setpoint_c));
    mix_in(summary_.fingerprint, state.heating ? 1U : 0U);
}

void Recorder::add(const Truth& truth, const ThermostatState& state, const Boiler& boiler) {
    const double hours = static_cast<double>(truth.tick_ms) / static_cast<double>(kHourMs);
    add_room(truth, hours);
    add_burner(truth, hours);
    add_fingerprint(truth, state);
    if (state.heating) {
        summary_.heating_hours += hours;
        summary_.flow_sum_ch += static_cast<double>(state.flow_setpoint_c) * hours;
    }
    summary_.gas_kwh = boiler.gas_kwh();
    if (truth.now_ms < next_line_ms_) {
        return;
    }
    next_line_ms_ = truth.now_ms + kLineMs;
    if (lines_.size() == kLines) {
        lines_.pop_front();
    }
    lines_.push_back({.at_ms = truth.now_ms,
                      .air_c = truth.air_c,
                      .outside_c = truth.outside_c,
                      .water_c = truth.water_c,
                      .flame = truth.flame,
                      .state = state,
                      .target_c = truth.settings.room_setpoint_c,
                      .room_silent_ms = truth.room.silent_ms,
                      .link_silent_ms = truth.link_silent_ms});
}

std::string Recorder::table() const {
    std::ostringstream text;
    text << "  time_s   room target filter outsd water F |  flow CH integ fail lost lock | room silent link silent\n"
         << std::fixed;
    for (const Line& line : lines_) {
        text << std::setprecision(0) << std::setw(8) << line.at_ms / kSecondMs << std::setprecision(2) << std::setw(7)
             << line.air_c << std::setw(7) << line.target_c << std::setw(7) << line.state.room_c << std::setw(6)
             << std::setprecision(1) << line.outside_c << std::setw(6) << line.water_c << std::setw(2)
             << (line.flame ? '*' : ' ') << " |" << std::setw(6) << line.state.flow_setpoint_c << std::setw(3)
             << line.state.heating << std::setw(6) << line.state.integral_c << std::setw(5) << line.state.room_failed
             << std::setw(5) << line.state.link_lost << std::setw(5) << line.state.locked_out << " |" << std::setw(12)
             << line.room_silent_ms / kSecondMs << std::setw(12) << line.link_silent_ms / kSecondMs << "\n";
    }
    return text.str();
}

}  // namespace ot3::sim
