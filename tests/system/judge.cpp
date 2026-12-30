#include "judge.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <sstream>

#include "explained.h"
#include "ot_word.h"

namespace ot3::sim {

namespace {

constexpr double kFlowK = 0.1;
constexpr double kRoomK = 0.05;
constexpr double kIntegralK = 0.1;
constexpr double kTrimK = 0.5;
constexpr std::int64_t kShiftMs = 2 * kMinuteMs;      // of a switch-on or switch-off
constexpr std::int64_t kLineShiftMs = 6 * kMinuteMs;  // every ID has been sent twice

bool same_number(float left, float right) {
    return (std::isnan(left) && std::isnan(right)) ||
           std::bit_cast<std::uint32_t>(left) == std::bit_cast<std::uint32_t>(right);
}

/// What no filter and no learned value can explain.
bool same_flags(const ThermostatState& left, const ThermostatState& right) {
    return left.hot_water == right.hot_water && left.cooling == right.cooling && left.link_lost == right.link_lost;
}

bool same_holds(const ThermostatState& left, const ThermostatState& right) {
    return left.locked_out == right.locked_out && left.window_open == right.window_open;
}

bool same_state(const ThermostatState& left, const ThermostatState& right) {
    return same_number(left.flow_setpoint_c, right.flow_setpoint_c) && left.heating == right.heating &&
           same_number(left.room_c, right.room_c) && same_number(left.outside_c, right.outside_c) &&
           left.room_failed == right.room_failed && same_flags(left, right) && same_holds(left, right);
}

bool remembers_the_same(const HybridMemory& left, const HybridMemory& right) {
    return same_number(left.trim_k, right.trim_k) && same_number(left.design_flow_c, right.design_flow_c) &&
           same_number(left.lowest_flow_c, right.lowest_flow_c) &&
           same_number(left.steady_flow_c, right.steady_flow_c) && same_number(left.guard_c, right.guard_c) &&
           same_number(left.outside_short_c, right.outside_short_c) &&
           same_number(left.outside_long_c, right.outside_long_c);
}

std::string text_of(const ThermostatState& state) {
    std::ostringstream text;
    text << "flow " << state.flow_setpoint_c << ", heating " << state.heating << ", room " << state.room_c
         << ", outside " << state.outside_c << ", integral " << state.integral_c << ", learned " << state.hybrid.trim_k
         << " " << state.hybrid.design_flow_c << " " << state.hybrid.lowest_flow_c << " " << state.hybrid.steady_flow_c
         << ", guard " << state.hybrid.guard_c << ", phase " << static_cast<int>(state.hybrid_phase)
         << ", outside filters " << state.hybrid.outside_short_c << " " << state.hybrid.outside_long_c << ", hot water "
         << state.hot_water << ", failed " << state.room_failed << ", lost " << state.link_lost;
    return text.str();
}

Difference difference(std::string_view what, const Simulation& original, const Simulation& fixed) {
    return {.at_ms = original.truth().now_ms,
            .text = std::string{what} + "\noriginal: " + text_of(original.state()) +
                    "\n   fixed: " + text_of(fixed.state())};
}

FlowApart both_of(const FlowApart& one, const FlowApart& other) {
    return {.lowest_k = std::min(one.lowest_k, other.lowest_k), .highest_k = std::max(one.highest_k, other.highest_k)};
}

/// At least one side pulses, and each is right to do what it does.
bool out_of_step(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    const bool both_pulse = left.hybrid_phase == HybridPhase::Pulses && right.hybrid_phase == HybridPhase::Pulses;
    return both_pulse || load_explains(truth, left, right);
}

/// Of the time, that Hybrid heats at low load.
double heating_share(const Truth& truth, const ThermostatState& state) {
    return state.hybrid_phase == HybridPhase::Pulses ? pulse_times(truth, state).share() : 1.0;
}

/// The output of the PID is at a limit that holds the integral, too.
bool is_held(const ThermostatState& state) {
    constexpr float kSameK = 0.01F;
    return state.heating && std::fabs(state.flow_setpoint_c - state.integral_c) <= kSameK;
}

}  // namespace

void Judge::Line::take(const Truth& truth) {
    for (const std::uint32_t bits : truth.words) {
        const Word word = unpack(bits);
        if (word.id == data_id::kStatus || word.type == WordType::WriteData) {
            words_[word.id] = {.at_ms = truth.now_ms, .data = word.data};
        }
    }
    if (truth.running_ms <= 0) {
        words_.clear();
    }
}

std::string Judge::Line::difference_from(const Line& other, std::int64_t now_ms, std::uint16_t explained_bits) const {
    constexpr std::int64_t kStillSentMs = 10 * kMinuteMs;
    const auto text = [](std::uint8_t id) { return "ID " + std::to_string(id) + " on the line"; };
    for (const auto& [id, sent] : words_) {
        const auto there = other.words_.find(id);
        const bool is_old = now_ms - sent.at_ms > kStillSentMs;
        const bool there_is_old = there == other.words_.end() || now_ms - there->second.at_ms > kStillSentMs;
        if (is_old != there_is_old) {
            return text(id);
        }
        // IDs 1 and 24 carry the flow setpoint and the room temperature, which are compared on their own.
        const bool compared_elsewhere = id == data_id::kFlowSetpoint || id == data_id::kRoomTemperature;
        if (is_old || compared_elsewhere) {
            continue;
        }
        const std::uint16_t ignored = id == data_id::kStatus ? explained_bits : std::uint16_t{0};
        if (((sent.data ^ there->second.data) & static_cast<std::uint16_t>(~ignored)) != 0) {
            return text(id);
        }
    }
    return {};
}

void Judge::look(const Simulation& original, const Simulation& fixed, Comparison& result) {
    const Truth& truth = original.truth();
    const bool acts = note_.may_act(truth, original.state());
    result.acted = result.acted || acts;
    acted_ = result.acted;
    quiet_ms_ = quiet_.update(truth.now_ms, result.acted && !acts);
    original_line_.take(truth);
    fixed_line_.take(fixed.truth());
    const bool equal = std::ranges::equal(truth.words, fixed.truth().words) &&
                       same_state(original.state(), fixed.state()) &&
                       same_number(original.state().integral_c, fixed.state().integral_c);
    result.differed = result.differed || !equal;
    if (!equal && !result.acted && !result.side_effect) {
        result.side_effect = difference("before the condition", original, fixed);
    }
    if (rooms_ == Rooms::Shared) {
        look_again(original, fixed, result);
    }
}

void Judge::look_again(const Simulation& original, const Simulation& fixed, Comparison& result) {
    const Truth& truth = original.truth();
    const ThermostatState& left = original.state();
    const ThermostatState& right = fixed.state();
    const EqualAgain& again = note_.equal_again;
    const std::int64_t last_ms =
        std::max({again.room_ms, again.output_ms, again.line_ms, again.integral_ms.value_or(0)});
    const auto algorithm = static_cast<std::size_t>(truth.settings.algorithm);
    acted_with_.at(algorithm) = acted_with_.at(algorithm) || (acted_ && quiet_ms_ == 0);
    result.equal_again_seen = result.equal_again_seen || is_due(last_ms);
    if (is_due(last_ms) && acted_with_.at(algorithm) && truth.settings.mode == HeatingMode::Heat) {
        result.looked_at_ms.at(algorithm) += truth.tick_ms;
    }
    // All of them in every tick, because they remember something.
    const std::array<std::string, 5> found{room_difference(left, right), output_difference(original, fixed),
                                           integral_difference(truth, left, right), trim_difference(truth, left, right),
                                           line_difference(truth, left, right)};
    const auto first = std::ranges::find_if(found, [](const std::string& text) { return !text.empty(); });
    if (first != found.end() && !result.not_equal_again) {
        result.not_equal_again = difference(*first, original, fixed);
    }
}

std::string Judge::room_difference(const ThermostatState& left, const ThermostatState& right) const {
    const bool one_unknown = std::isnan(left.room_c) != std::isnan(right.room_c);
    return is_judged(note_.may_differ.room, note_.equal_again.room_ms) &&
                   (one_unknown || apart(left.room_c, right.room_c) > kRoomK)
               ? "room"
               : "";
}

/// Hybrid holds back for 15 minutes, pulses with pauses of 20 and then raises the flow slowly (spec 04, 4.10 and 4.11).
/// If both remember different things, all of this comes at other times.
bool Judge::may_shift(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    const auto follows_demand = [](HybridPhase phase) {
        return phase == HybridPhase::Rests || phase == HybridPhase::Heats || phase == HybridPhase::Limited;
    };
    const bool other_phase = left.hybrid_phase != right.hybrid_phase || !follows_demand(left.hybrid_phase);
    return other_phase_.update(truth.now_ms, other_phase) && !remembers_the_same(left.hybrid, right.hybrid);
}

/// While both pulse, each may heat for the part of the time that belongs to its demand.
bool Judge::heats_more_or_less(const Simulation& original, const Simulation& fixed, bool due) {
    const Truth& truth = original.truth();
    const ThermostatState& left = original.state();
    const ThermostatState& right = fixed.state();
    const bool left_heats = original_burner_.heats(truth, left);
    const bool right_heats = fixed_burner_.heats(fixed.truth(), right);
    if (!due) {
        balance_ = {};
        return false;
    }
    const double expected_more =
        out_of_step(truth, left, right) ? heating_share(truth, left) - heating_share(truth, right) : 0.0;
    return balance_.update(truth.tick_ms, left_heats, right_heats, expected_more);
}

/// Hybrid begins with the temperature of the water and then raises the flow slowly. The two boilers have heated at
/// other times before.
double Judge::start_apart(const Simulation& original, const Simulation& fixed) {
    const Truth& truth = original.truth();
    if (original.state().heating && fixed.state().heating) {
        both_heat_ms_ += truth.tick_ms;
    } else {
        both_heat_ms_ = 0;
        water_apart_k_ = std::abs(truth.water_c - fixed.truth().water_c);
    }
    return both_heat_ms_ < kRampMs ? water_apart_k_ : 0.0;
}

/// Heating or not, and the flow setpoint, except what the notes of the fix explain.
bool Judge::other_heat(const Simulation& original, const Simulation& fixed, const Stays& stays) {
    const Truth& truth = original.truth();
    const ThermostatState& left = original.state();
    const ThermostatState& right = fixed.state();
    const double start_k = start_apart(original, fixed);
    fallback_apart_.update(truth, left, right);
    stage_lag_.update(truth, left);
    if (left.heating != right.heating) {
        return !(stays.integral && floor_explains(truth, left, right, kFlowK)) &&
               !(stays.hybrid && (limit_explains(truth, left, right) || demand_explains(truth, left, right)));
    }
    if (!left.heating) {
        return false;
    }
    FlowApart explained;
    double tolerance_k = kFlowK;
    if (stays.integral) {
        explained = explained_by_integral(truth, left, right);
    } else if (stays.hybrid) {
        explained = explained_by_memory(truth, left, right, fixed.truth().water_c - truth.water_c);
        explained = both_of(explained, fallback_apart_.explained());
        tolerance_k += start_k + stage_lag_.most_k();
    }
    const double flow_k = static_cast<double>(right.flow_setpoint_c) - static_cast<double>(left.flow_setpoint_c);
    return flow_k < explained.lowest_k - tolerance_k || flow_k > explained.highest_k + tolerance_k;
}

/// The last pulse of one side against that of the other. The demand moves a little between them.
bool Judge::pulses_are_as_hot(const Simulation& original, const Simulation& fixed) const {
    constexpr double kMovesK = 1.0;
    const double flow_k = fixed_burner_.last_flow_c() - original_burner_.last_flow_c();
    const FlowApart explained = both_of(explained_by_memory(original.truth(), original.state(), fixed.state(), 0.0),
                                        fallback_apart_.explained());
    return !(flow_k < explained.lowest_k - kMovesK || flow_k > explained.highest_k + kMovesK);
}

std::string Judge::output_difference(const Simulation& original, const Simulation& fixed) {
    const Truth& truth = original.truth();
    const ThermostatState& left = original.state();
    const ThermostatState& right = fixed.state();
    // The integral and the memory explain a difference only where they are part of the output: with a failed sensor the
    // flow setpoint is fixed (spec 01, 8.4), and the same on both sides.
    const UserSettings& settings = truth.settings;
    const bool heats = settings.mode == HeatingMode::Heat && !(left.room_failed && right.room_failed);
    const Stays stays{
        .integral = heats && !note_.equal_again.integral_ms && settings.algorithm == Algorithm::Pid,
        .hybrid = heats && note_.equal_again.hybrid_stays_different && settings.algorithm == Algorithm::Hybrid};
    const bool other = other_heat(original, fixed, stays) || !same_holds(left, right);
    const bool due = output_is_judged(truth);
    const bool other_flags =
        (is_judged(note_.may_differ.flags, note_.equal_again.output_ms) && !same_flags(left, right)) ||
        (is_judged(note_.may_differ.room, note_.equal_again.output_ms) && left.room_failed != right.room_failed);
    const bool shifts = may_shift(truth, left, right) && stays.hybrid;
    const std::int64_t tick_ms = truth.tick_ms;
    const bool flags_too_long = other_flags_.update(tick_ms, other_flags, kShiftMs);
    const bool too_long = other_output_.update(tick_ms, due && other && !shifts, kShiftMs);
    // One pulses while the other pauses: only the net heating time counts, see heats_more_or_less. If both heat, their
    // flow is compared as always.
    const bool only_net_time = shifts && left.heating != right.heating && out_of_step(truth, left, right);
    const bool one_rests = limit_explains(truth, left, right) || demand_explains(truth, left, right);
    const bool uneven = heats_more_or_less(original, fixed, due && stays.hybrid && !one_rests);
    const bool too_often = other_times_.update(only_net_time ? 0 : tick_ms, due && other, kMostShiftMs);
    const bool other_pulses = due && other && only_net_time && !pulses_are_as_hot(original, fixed);
    const bool wrong_pulses = other_pulses_.update(tick_ms, other_pulses, kMostShiftMs) && other_pulses;
    const bool found = (flags_too_long && other_flags) || wrong_pulses ||
                       (due && other && (too_often || uneven || (too_long && !shifts)));
    return found ? "output" : "";
}

/// Both trims move with the error of the same room, at the speed of their own gain, or stand still while their own note
/// says so. Whatever drives them further apart is a fault. While only one of them is asked for heat, their paths may
/// part.
std::string Judge::trim_difference(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    constexpr double kMoreK = 1.1;  // the speed is computed from the values after the pass
    const double apart_k = apart(left.hybrid.trim_k, right.hybrid.trim_k);
    const bool same_phase = left.hybrid_phase == right.hybrid_phase;
    // Both set their trim anew, each from its own demand (spec 04, 4.6 and 4.7). MemoryRule knows the right value.
    constexpr std::int64_t kStageMs = 12 * kSecondMs;
    constexpr float kMovedK = 0.5F;
    const bool on_fallback = left.hybrid.on_fallback || right.hybrid.on_fallback;
    if (std::abs(truth.settings.room_setpoint_c - target_c_) > kMovedK || on_fallback) {
        set_anew_ms_ = truth.now_ms;
    }
    target_c_ = truth.settings.room_setpoint_c;
    original_trim_.update(truth, left);
    fixed_trim_.update(truth, right);
    const bool may_be_set = truth.now_ms - set_anew_ms_ <= kStageMs + 2 * truth.tick_ms;
    if (output_is_judged(truth) && same_phase && had_same_phase_ && !may_be_set) {
        const double seconds = static_cast<double>(truth.tick_ms) / static_cast<double>(kSecondMs);
        const double may_grow_k =
            kMoreK * seconds * std::abs(original_trim_.speed(truth, left) - fixed_trim_.speed(truth, right));
        trim_grown_k_ = std::max(trim_grown_k_ + apart_k - trim_apart_k_ - may_grow_k, 0.0);
    }
    had_same_phase_ = same_phase;
    trim_apart_k_ = apart_k;
    return trim_grown_k_ > kTrimK ? "trim" : "";
}

std::string Judge::integral_difference(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    const double apart_k = apart(left.integral_c, right.integral_c);
    if (const std::optional<std::int64_t>& after_ms = note_.equal_again.integral_ms) {
        return is_judged(note_.may_differ.integral, *after_ms) && apart_k > kIntegralK ? "integral" : "";
    }
    if (!is_due(note_.equal_again.room_ms)) {
        integral_apart_k_.reset();
        integral_kept_k_ = 0.0;
        return {};
    }
    // After a restart both begin with the same number, until each gets its own back.
    if (truth.running_ms <= 0) {
        integral_kept_k_ = std::max(integral_kept_k_, integral_last_k_);
        return {};
    }
    integral_last_k_ = apart_k;
    // A new limit reaches both within the time for the slow IDs, but not in the same second. Until then the integral
    // of one side is still held at the old one (spec 02, 4.5, 4.6, 4.8).
    if (!limits_are_settled(truth) && is_held(left) != is_held(right)) {
        integral_apart_k_ = apart_k;
        return {};
    }
    // Both add the same from now on, so the distance can only stay, or shrink at the bounds.
    const bool grows = integral_apart_k_ && apart_k > std::max(*integral_apart_k_, integral_kept_k_) + kIntegralK;
    integral_apart_k_ = std::min(integral_apart_k_.value_or(apart_k), apart_k);
    return grows ? "integral: the distance grows" : "";
}

std::string Judge::line_difference(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    constexpr std::uint16_t kFollowsHeating = 0x2100;  // CH and summer bit of ID 0: they are part of the output
    constexpr std::uint16_t kFollowsOutside = 0x0800;  // "outside temperature compensation active"
    const bool one_unknown = std::isnan(left.outside_c) != std::isnan(right.outside_c) ||
                             left.hybrid.on_fallback != right.hybrid.on_fallback;
    const auto explained = static_cast<std::uint16_t>(kFollowsHeating | (one_unknown ? kFollowsOutside : 0));
    const std::string text = is_judged(note_.may_differ.line, note_.equal_again.line_ms)
                                 ? fixed_line_.difference_from(original_line_, truth.now_ms, explained)
                                 : "";
    return other_line_.update(truth.tick_ms, !text.empty(), kLineShiftMs) ? text : "";
}

}  // namespace ot3::sim
