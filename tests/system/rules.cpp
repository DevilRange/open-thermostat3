#include "rules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

#include "boiler.h"
#include "expectation.h"

namespace ot3::sim {

namespace {

constexpr double kToleranceC = 0.02;  // f8.8 has steps of 0.004
constexpr std::int64_t kPassesMs = 3 * kSecondMs;
/// So long after a sensor has come back its failure has to be over: periods of the sensor, and this time.
constexpr std::int64_t kEndsAfterPeriods = 2;
constexpr std::int64_t kEndsAfterMs = 5 * kPassesMs;
constexpr std::int64_t kLongestLockMs = 3 * 300 * kSecondMs;  // spec 04, H1: 3 x minOffSec
/// It begins anew as long as the room falls and the boiler still reports CH (spec 04, 4.8 and H2). That bit follows
/// after two equal answers to ID 0, at most 15 s with a slow boiler.
constexpr std::int64_t kLongestWindowMs = 31 * kMinuteMs;
constexpr std::int64_t kLockReserveMs = 10 * kSecondMs;
constexpr double kDrainReserve = 1.2;
constexpr std::int64_t kHybridHeatsAfterMs = kHourMs;  // window, lock and a rise one after the other
constexpr std::int64_t kSameViolationMs = 5 * kMinuteMs;

template <typename... Parts>
std::string text_of(const Parts&... parts) {
    std::ostringstream text;
    (text << ... << parts);
    return text.str();
}

}  // namespace

std::string_view name_of(Rule rule) {
    constexpr std::array<std::string_view, static_cast<std::size_t>(Rule::Count)> kNames{
        "mode off never heats",
        "setpoint within limits",
        "heating only with a setpoint above 10",
        "fallback without a room value",
        "fallback without a link",
        "fallback without an outside value",
        "lock-outs and fallbacks end",
        "messages keep flowing",
        "messages tell the state",
        "a cold room gets heat",
        "a warm room stops the heating",
        "frost protection",
        "heating does not flutter",
        "hot water as the user wants",
        "integral kept over a restart",
        "a fresh value counts",
        "what it remembers follows from what came",
    };
    return kNames.at(static_cast<std::size_t>(rule));
}

void RuleBook::report(const Truth& truth, Rule rule, const std::string& text) {
    const auto last = std::find_if(violations_.rbegin(), violations_.rend(),
                                   [rule](const Violation& violation) { return violation.rule == rule; });
    if (last != violations_.rend() && truth.now_ms - last->until_ms <= kSameViolationMs) {
        last->until_ms = truth.now_ms;
        return;
    }
    violations_.push_back({.rule = rule, .at_ms = truth.now_ms, .until_ms = truth.now_ms, .text = text});
}

void RuleBook::check(const Truth& truth, const ThermostatState& state) {
    rests_ = burner_rest_.update(truth, state);
    for (const MessageRules::Finding& finding : messages_.check(truth, state)) {
        report(truth, finding.rule, finding.text);
    }
    if (truth.running_ms > 0) {
        check_setpoint(truth, state);
        check_memory(truth, state);
        check_outside_value(truth, state);
        check_lockouts(truth, state);
        check_substitute(truth, state);
    }
    check_expected(truth, state);
    check_room(truth, state);
    check_frost(truth, state);
    check_fluttering(truth, state);
    check_boost(truth);
    check_hot_water(truth);
    if (const std::string text = kept_integral_.check(truth, state); !text.empty()) {
        report(truth, Rule::IntegralKept, text);
    }
}

void RuleBook::check_setpoint(const Truth& truth, const ThermostatState& state) {
    const auto flow_c = static_cast<double>(state.flow_setpoint_c);
    if (!std::isfinite(flow_c) || flow_c < kIdleFlowC || flow_c > truth.highest_flow_lately_c + kToleranceC) {
        report(truth, Rule::SetpointWithinLimits,
               text_of("flow setpoint ", flow_c, ", highest allowed ", truth.highest_flow_lately_c));
    }
    const double user_limit_c = std::floor(static_cast<double>(truth.settings.ch_max_c));
    const bool user_limit_acts =
        user_limit_c > kIdleFlowC && std::min(truth.settings_age_ms, truth.running_ms) > kPassesMs + 2 * truth.tick_ms;
    if (user_limit_acts && flow_c > user_limit_c + kToleranceC) {
        report(truth, Rule::SetpointWithinLimits,
               text_of("flow setpoint ", flow_c, " above the user's maximum ", user_limit_c));
    }
    if (state.heating && !(flow_c > kIdleFlowC)) {
        report(truth, Rule::HeatingNeedsSetpoint, text_of("heating requested with flow setpoint ", flow_c));
    }
}

void RuleBook::check_expected(const Truth& truth, const ThermostatState& state) {
    const Expectation expected = truth.running_ms > 0 ? expected_output(truth) : Expectation{};
    const bool same = static_cast<std::uint8_t>(expected.kind) == expected_kind_ &&
                      static_cast<std::uint8_t>(expected.rule) == expected_rule_ && expected.flow_c == expected_flow_c_;
    expected_kind_ = static_cast<std::uint8_t>(expected.kind);
    expected_rule_ = static_cast<std::uint8_t>(expected.rule);
    expected_flow_c_ = expected.flow_c;
    const std::int64_t held_ms = expected_.update(truth.now_ms, same && expected.kind != Expectation::Kind::Nothing);
    if (held_ms <= expected.grace_ms) {
        return;
    }
    if (expected.kind == Expectation::Kind::NoHeating) {
        if (state.heating || static_cast<double>(state.flow_setpoint_c) > kIdleFlowC + kToleranceC) {
            report(
                truth, expected.rule,
                text_of("no heating expected, but heating ", state.heating, ", flow setpoint ", state.flow_setpoint_c));
        }
        return;
    }
    if (!state.heating || (limits_are_settled(truth) &&
                           std::abs(static_cast<double>(state.flow_setpoint_c) - expected.flow_c) > kToleranceC)) {
        report(truth, expected.rule,
               text_of("flow setpoint ", expected.flow_c, " expected, but heating ", state.heating, ", flow setpoint ",
                       state.flow_setpoint_c));
    }
}

void RuleBook::check_substitute(const Truth& truth, const ThermostatState& state) {
    const UserSettings& settings = truth.settings;
    // The main loop finds a sensor failed or good again. The flow setpoint follows in the next control step, up to
    // 1000 ms later (spec 01, section 5).
    const bool same_room_state = state.room_failed == room_failed_;
    room_failed_ = state.room_failed;
    const bool output_follows = room_state_.update(truth.now_ms, same_room_state) > kPassesMs;
    const bool room_decides = output_follows && settings.mode == HeatingMode::Heat &&
                              settings.algorithm == Algorithm::Curve && truth.room.good_ms > 0 &&
                              limits_are_settled(truth);
    const std::int64_t hold_ms = truth.outside_known ? kCurveHoldMs : 0;
    const std::int64_t gone_ms =
        uses_boiler_outside(settings) ? truth.boiler_outside_gone_ms : truth.outside.silent_ms - truth.outside.limit_ms;
    const std::int64_t since_ms = std::min({gone_ms - hold_ms, truth.settings_age_ms});
    if (!room_decides || waits_for_boiler_outside(truth) || since_ms < 3 * kPassesMs || !state.heating) {
        return;
    }
    // A failed room sensor comes first (01, 8.4), until it has been good for two polls (4.2).
    const bool room_failed =
        state.room_failed && truth.room.good_ms <= kEndsAfterPeriods * truth.room.period_ms + kEndsAfterMs;
    const double expected_c = limited_flow(
        room_failed ? static_cast<double>(settings.sensor_failure_setpoint_c) : curve_flow(settings, kCurveSubstituteC),
        truth);
    if (std::abs(static_cast<double>(state.flow_setpoint_c) - expected_c) > kToleranceC) {
        report(truth, Rule::OutsideFallback,
               text_of("outside value missing for ", truth.outside.silent_ms / kMinuteMs, " min: flow setpoint ",
                       expected_c, " expected, not ", state.flow_setpoint_c));
    }
}

void RuleBook::check_memory(const Truth& truth, const ThermostatState& state) {
    if (const std::string found = memory_.check(truth, state, rests_); !found.empty()) {
        report(truth, Rule::MemoryFollows, found);
    }
}

/// Good values go on coming, so there is one.
void RuleBook::check_outside_value(const Truth& truth, const ThermostatState& state) {
    const std::int64_t known_after_ms = 2 * truth.outside.period_ms + 5 * kPassesMs;
    if (std::isnan(state.outside_c) && std::min(truth.outside.good_ms, truth.running_ms) > known_after_ms) {
        report(truth, Rule::FreshValueCounts,
               text_of("good outside values have come for ", truth.outside.good_ms / kSecondMs,
                       " s, but it counts as unknown"));
    }
}

void RuleBook::check_lockouts(const Truth& truth, const ThermostatState& state) {
    if (state.room_failed && truth.room.good_ms > kEndsAfterPeriods * truth.room.period_ms + kEndsAfterMs) {
        report(truth, Rule::LockoutEnds,
               text_of("the sensor has been good for ", truth.room.good_ms / kSecondMs,
                       " s, but the failure state goes on"));
    }
    if (state.link_lost && truth.link_good_ms > 2 * kPassesMs) {
        report(truth, Rule::LockoutEnds,
               text_of("the boiler has answered for ", truth.link_good_ms / kSecondMs, " s, but counts as lost"));
    }
    // Hybrid is asked only while it is the chosen algorithm, not without a link and not in manual mode; a failed sensor
    // counts as manual, with or without heating (spec 01, 4.2 and 4.7). Otherwise its lock and its window hold nothing
    // back, and it can end them only in its next pass. In mode off it is asked.
    const UserSettings& settings = truth.settings;
    const bool asked = settings.algorithm == Algorithm::Hybrid && settings.mode != HeatingMode::Manual &&
                       !state.room_failed && !state.link_lost;
    const bool was_asked =
        hybrid_asked_.update(truth.now_ms, asked) > kLockReserveMs && truth.link_good_ms > kLockReserveMs;
    const std::int64_t locked_ms = locked_out_.update(truth.now_ms, state.locked_out);
    if (was_asked && locked_ms > kLongestLockMs + kLockReserveMs) {
        report(truth, Rule::LockoutEnds, "lock after a short burn longer than 15 min");
    }
    const bool assumed = state.window_open && !truth.window_open && !falls_fast(truth.now_ms, state.room_c);
    const std::int64_t assumed_ms = window_.update(truth.now_ms, assumed);
    if (was_asked && assumed_ms > kLongestWindowMs + kLockReserveMs) {
        report(truth, Rule::LockoutEnds, "open window assumed for more than 30 min, but it is closed");
    }
}

/// Three drops in a row faster than 2.4 K/h begin the 30 minutes anew (spec 04, 4.8). A sensor with false values can
/// cause them too: the filter then follows for a quarter of an hour.
bool RuleBook::falls_fast(std::int64_t now_ms, float room_c) {
    constexpr float kDropK = 0.04F;  // in one minute
    constexpr int kDrops = 3;
    if (now_ms - fall_checked_ms_ >= kMinuteMs) {
        drops_ = room_c < fall_from_c_ - kDropK ? drops_ + 1 : 0;
        fall_checked_ms_ = now_ms;
        fall_from_c_ = room_c;
    }
    return drops_ >= kDrops;
}

void RuleBook::check_room(const Truth& truth, const ThermostatState& state) {
    const std::optional<FlowBounds> bounds = bounds_.update(truth);
    // Hybrid may pause in a cold room when it pulses at low load. The drain is what evens out its smallest share of
    // heating, with a reserve.
    const bool hybrid = truth.settings.algorithm == Algorithm::Hybrid;
    const std::int64_t limit_ms = hybrid ? kHybridHeatsAfterMs : kMinuteMs;
    const double share = bounds ? bounds->least_share : 1.0;
    too_little_heat_.set_drain(hybrid ? std::max((1.0 - share) / share * kDrainReserve, 1.0) : kDrain);
    const auto flow_c = static_cast<double>(state.flow_setpoint_c);
    const bool waits = short_burn_pause_.update(truth, state, bounds ? bounds->lowest_demand_c : kIdleFlowC);
    const bool too_little = bounds && (state.heating ? flow_c < bounds->lowest_c - kToleranceC : !bounds->may_rest);
    const bool too_much = bounds && state.heating && (!bounds->may_heat || flow_c > bounds->highest_c + kToleranceC);
    const auto situation = [&truth, &state, &bounds] {
        return text_of("room ", truth.room.value_c, ", target ", truth.settings.room_setpoint_c, ", heating ",
                       state.heating, " with ", state.flow_setpoint_c, "; possible: ", bounds->may_rest ? "rest, " : "",
                       bounds->may_heat ? "heating with " : "no heating, ", bounds->lowest_c, " to ",
                       bounds->highest_c);
    };
    const bool is_excused = too_little && (waits || rests_);  // counts neither as wrong nor as good
    if (!is_excused && too_little_heat_.update(truth.tick_ms, too_little, limit_ms) && too_little) {
        report(truth, Rule::ColdRoomGetsHeat, situation());
    }
    if (too_much_heat_.update(truth.tick_ms, too_much, limit_ms) && too_much) {
        report(truth, Rule::WarmRoomStops, situation());
    }
}

void RuleBook::check_frost(const Truth& truth, const ThermostatState& state) {
    constexpr double kFrostC = 5.8;  // it begins at 6 (spec 04, 4.10, step 2)
    constexpr double kFrostFlowC = 35.0;
    const UserSettings& settings = truth.settings;
    const bool protects = settings.algorithm == Algorithm::Hybrid &&
                          (settings.mode == HeatingMode::Off || settings.mode == HeatingMode::Heat);
    const bool frost = protects && truth.running_ms > kMinuteMs && truth.link_good_ms > kPassesMs &&
                       !truth.room.pending && truth.room.good_ms > 2 * truth.room.period_ms + kMinuteMs &&
                       truth.room_lately && truth.room_lately->highest_c < kFrostC;
    const double lowest_c = std::min(kFrostFlowC, truth.highest_flow_c) - kToleranceC;
    const bool missing =
        frost &&
        (!state.heating || (limits_are_settled(truth) && static_cast<double>(state.flow_setpoint_c) < lowest_c));
    if (frost_.update(truth.tick_ms, missing, kMinuteMs) && missing) {
        report(truth, Rule::FrostProtection,
               text_of("room ", truth.room.value_c, ", heating ", state.heating, " with ", state.flow_setpoint_c));
    }
}

/// The weekly boost writes 60 C into the boiler for one hour (spec 01, 4.11). Afterwards the user's setpoint has to
/// come back, also if the line was dead at that moment, and also while hot water is off.
void RuleBook::check_boost(const Truth& truth) {
    constexpr double kBoostC = 60.0;
    // ID 56 has its turn once per round of the slow IDs; with a slow boiler that takes longer (spec 02, 4.5 and 4.8).
    const std::int64_t back_ms = std::max(kMinuteMs, slow_rounds_ms(truth, 1));
    const std::int64_t boost_ms = 60 * kMinuteMs + back_ms;
    const UserSettings& settings = truth.settings;
    const std::optional<HotWaterRange> range = hot_water_range(*truth.knobs);
    const double boost_c = within(range, kBoostC);  // B146
    const double own_c = within(range, std::floor(static_cast<double>(settings.hot_water_setpoint_c)));
    const bool is_boosted = settings.legionella_boost && truth.boiler_hot_water_c == boost_c && own_c != boost_c;
    const std::int64_t boosted_ms = boosted_.update(truth.now_ms, is_boosted);
    // A new setpoint while hot water is off is not sent (B18), so then the 60 may come from an older setting.
    if (boosted_ms > boost_ms && limits_are_settled(truth) && truth.settings_age_ms > boosted_ms) {
        report(truth, Rule::HotWaterAsWanted,
               text_of("the boiler still has ", boost_c, " C for hot water, ", boosted_ms / kMinuteMs,
                       " min after a boost began"));
    }
}

/// The user's setpoint reaches the boiler: ID 56 is not only read. During the boost, 60 is right, too.
void RuleBook::check_hot_water(const Truth& truth) {
    const UserSettings& settings = truth.settings;
    const double own_c =
        within(hot_water_range(*truth.knobs), std::floor(static_cast<double>(settings.hot_water_setpoint_c)));
    const std::int64_t since_ms = std::min({truth.settings_age_ms, truth.link_good_ms, truth.running_ms});
    const bool is_due = settings.hot_water && !truth.knobs->is_on(Knob::BoilerSimple) &&
                        since_ms > slow_rounds_ms(truth, 2) + kMinuteMs;
    if (is_due && truth.boiler_hot_water_c != own_c && !settings.legionella_boost) {
        report(truth, Rule::HotWaterAsWanted,
               text_of("the boiler has ", truth.boiler_hot_water_c, " C for hot water, the user wants ", own_c));
    }
}

void RuleBook::check_fluttering(const Truth& truth, const ThermostatState& state) {
    constexpr std::int64_t kSpanMs = 10 * kMinuteMs;
    // The user may switch the room filter off (spec 01, 4.3 and section 6: factor up to 1). Then every value of the
    // sensor may cross the threshold. Neither the band (spec 01, 4.6) nor Hybrid (spec 04, 4.10, steps 6 and 8) has a
    // shortest time for heating or resting, so once in two values, that is once in 10 s, is possible.
    constexpr double kHardlyFiltered = 0.1;
    const bool is_filtered = room_filter_factor(truth.settings) < kHardlyFiltered;
    const std::size_t most_starts = is_filtered ? 20 : 60;
    if (state.heating && !heating_) {
        heating_starts_ms_.push_back(truth.now_ms);
    }
    heating_ = state.heating;
    while (!heating_starts_ms_.empty() && heating_starts_ms_.front() < truth.now_ms - kSpanMs) {
        heating_starts_ms_.pop_front();
    }
    if (heating_starts_ms_.size() > most_starts) {
        report(truth, Rule::NoFluttering,
               text_of("heating switched on ", heating_starts_ms_.size(), " times in 10 minutes"));
    }
}

}  // namespace ot3::sim
