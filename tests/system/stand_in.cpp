#include "stand_in.h"

#include <cmath>
#include <limits>

#include "ot3/elapsed.h"
#include "sensors.h"

namespace ot3::sim {

namespace {

constexpr float kIdleC = 10.0F;
constexpr float kPowerOnValueC = 85.0F;  // what a DS18B20 reports before its first measurement
constexpr std::uint32_t kControlMs = 1000;
constexpr std::uint32_t kWiredLimitMs = 120'000;
constexpr std::uint32_t kBuiltinPollMs = 10'000;   // spec 01, 4.2
constexpr std::uint32_t kOutsideEveryMs = 60'000;  // the curve has no band where it reaches "off"
constexpr std::uint32_t kPushedLimitMs = 960'000;
constexpr std::uint32_t kPushedLimitOfOriginalMs = 120'000;
constexpr std::uint32_t kBleLimitMs = 180'000;
constexpr std::uint32_t kWeatherLimitMs = 900'000;
constexpr std::uint32_t kCurveHoldMs = 4 * 3600 * 1000;
constexpr float kStartIntegralC = 30.0F;

std::uint32_t outside_limit_ms(OutsideSource source) {
    switch (source) {
        case OutsideSource::External:
            return kWiredLimitMs;
        case OutsideSource::Pushed:
            return kPushedLimitMs;
        case OutsideSource::Diyless:
            return 0;  // a service that is never asked: the boiler's value or, at once, the substitute
        default:
            return kWeatherLimitMs;
    }
}

bool from_boiler(OutsideSource source) {
    return source == OutsideSource::Boiler || source == OutsideSource::BoilerDefault;
}

StandInLink::Faults link_faults(Mistake mistake) {
    return {.compares_directly = mistake == Mistake::LinkStopsAtWrap,
            .heating_bit_stuck = mistake == Mistake::HeatingBitStuck,
            .ignores_loss = mistake == Mistake::LinkLossIgnored,
            .silent_after_restart = mistake == Mistake::LinkStopsAfterRestart,
            .ignores_hot_water_range = mistake == Mistake::HotWaterRangeIgnored};
}

}  // namespace

std::string_view name_of(Mistake mistake) {
    constexpr std::array<std::string_view, static_cast<std::size_t>(Mistake::Count)> kNames{
        "none",
        "heats when off",
        "setpoint above maximum",
        "setpoint not a number",
        "heating without setpoint",
        "sensor loss ignored",
        "failure never ends",
        "manual needs room",
        "link loss ignored",
        "outside loss ignored",
        "curve gives up",
        "lock-out never ends",
        "link stops at wrap",
        "link stops after restart",
        "heating bit stuck",
        "cold room ignored",
        "warm room ignored",
        "zero at the start",
        "hot-water range ignored",
    };
    return kNames.at(static_cast<std::size_t>(mistake));
}

StandIn::StandIn(const StandInOptions& options) : options_(options), link_(link_faults(options.mistake)) {}

void StandIn::start(StartReason reason, const StepInput& first) {
    if (reason == StartReason::PowerOn) {
        saved_integral_c_ = kStartIntegralC;
    }
    memory_ = {};
    memory_.integral_c = saved_integral_c_;
    memory_.room_source = first.settings.room_source;
    memory_.outside_source = first.settings.outside_source;
    for (Source& source : memory_.room) {
        source.since_ms = first.now_ms;
    }
    memory_.outside.since_ms = first.now_ms;
    if (has(Mistake::ZeroAtTheStart)) {
        memory_.last_room_c = 0.0F;
    }
    link_.start(first.now_ms, reason);
}

void StandIn::step(const StepInput& input, std::vector<std::uint8_t>& to_stm32) {
    link_.take(input.now_ms, input.from_stm32);
    choose_sources(input);
    take_readings(input);
    update_room(input);
    update_outside(input);
    if (!memory_.last_control_ms || has_elapsed(input.now_ms, *memory_.last_control_ms, kControlMs)) {
        memory_.last_control_ms = input.now_ms;
        control(input);
    }
    const UserSettings& settings = input.settings;
    link_.send(input.now_ms,
               {.flow_c = memory_.flow_c,
                .heating = memory_.heating,
                .hot_water = settings.hot_water,
                .room_target_c = settings.room_setpoint_c,
                .room_c = memory_.filtered_c,
                .hot_water_c = settings.hot_water_setpoint_c,
                .user_limit_c = settings.ch_max_c > kIdleC ? std::floor(settings.ch_max_c) : 0.0F},
               to_stm32);
}

ThermostatState StandIn::state() const {
    constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
    return {.flow_setpoint_c = memory_.flow_c,
            .heating = memory_.heating,
            .hot_water = false,
            .cooling = false,
            .room_c = memory_.filtered_c.value_or(kNone),
            .outside_c = memory_.last_outside_c.value_or(kNone),
            .integral_c = memory_.integral_c,
            .hybrid = {},
            .room_failed = memory_.room_failed,
            .link_lost = link_.lost(),
            .locked_out = memory_.locked_since_ms.has_value(),
            .window_open = false};
}

void StandIn::choose_sources(const StepInput& input) {
    if (input.settings.room_source != memory_.room_source) {
        memory_.room_source = input.settings.room_source;
        if (memory_.room_source != RoomSource::External) {
            memory_.room.at(static_cast<std::size_t>(memory_.room_source)) = {std::nullopt, input.now_ms};
        }
    }
    if (input.settings.outside_source != memory_.outside_source) {
        memory_.outside_source = input.settings.outside_source;
        memory_.outside = {std::nullopt, input.now_ms};
    }
}

void StandIn::take_readings(const StepInput& input) {
    const auto take = [&input](Source& source, std::optional<float> value_c, std::uint32_t every_ms) {
        if (!value_c) {
            return;
        }
        source.since_ms = input.now_ms;
        if (!source.value_c || has_elapsed(input.now_ms, source.taken_ms, every_ms)) {
            source.value_c = value_c;
            source.taken_ms = input.now_ms;
        }
    };
    std::optional<float> external_c = link_.take_external();
    if (external_c == kPowerOnValueC) {
        external_c.reset();
    }
    const auto usable = [](const std::optional<float>& pushed_c) {
        return pushed_c && is_nonsense(*pushed_c) ? std::nullopt : pushed_c;
    };
    const std::array<std::optional<float>, 4> room{input.builtin_c, usable(input.pushed_room_c), input.ble_c,
                                                   external_c};
    for (std::size_t i = 0; i < room.size(); ++i) {
        take(memory_.room.at(i), room.at(i), i == 0 ? kBuiltinPollMs : 0);
    }
    switch (memory_.outside_source) {
        case OutsideSource::External:
            take(memory_.outside, external_c, kOutsideEveryMs);
            break;
        case OutsideSource::Pushed:
            take(memory_.outside, usable(input.pushed_outside_c), kOutsideEveryMs);
            break;
        case OutsideSource::Boiler:
        case OutsideSource::BoilerDefault:
            memory_.outside.value_c = link_.outside_c();
            break;
        case OutsideSource::Diyless:
            take(memory_.outside, link_.outside_c(), 0);
            break;
        default:
            take(memory_.outside, input.weather_c, kOutsideEveryMs);
            break;
    }
}

std::uint32_t StandIn::room_limit_ms() const {
    if (memory_.room_source == RoomSource::Pushed) {
        return options_.pushed_values_last_16_minutes ? kPushedLimitMs : kPushedLimitOfOriginalMs;
    }
    return memory_.room_source == RoomSource::Ble ? kBleLimitMs : kWiredLimitMs;
}

void StandIn::update_room(const StepInput& input) {
    const Source& source = memory_.room.at(static_cast<std::size_t>(memory_.room_source));
    const bool silent = has_elapsed(input.now_ms, source.since_ms, room_limit_ms());
    const bool fix_acts = memory_.room_source == RoomSource::Pushed && options_.pushed_values_last_16_minutes &&
                          has_elapsed(input.now_ms, source.since_ms, kPushedLimitOfOriginalMs);
    trace_ = trace_ || (options_.fix_leaves_trace && fix_acts);
    if (silent && !has(Mistake::SensorLossIgnored)) {
        memory_.room_failed = true;
        return;
    }
    if (source.value_c) {
        memory_.last_room_c = source.value_c;
        memory_.room_failed = memory_.room_failed && has(Mistake::FailureNeverEnds);
    }
}

void StandIn::update_outside(const StepInput& input) {
    const Source& outside = memory_.outside;
    const std::uint32_t age_ms = elapsed_ms(input.now_ms, outside.since_ms);
    const bool valid = from_boiler(memory_.outside_source) || age_ms <= outside_limit_ms(memory_.outside_source);
    if (outside.value_c && valid) {
        memory_.last_outside_c = outside.value_c;
        memory_.last_outside_ms = input.now_ms;
        memory_.last_is_of_boiler =
            from_boiler(memory_.outside_source) || memory_.outside_source == OutsideSource::Diyless;
    }
}

std::optional<float> StandIn::curve_outside(const StepInput& input) const {
    const Source& outside = memory_.outside;
    if (from_boiler(memory_.outside_source)) {
        const bool goes_on = memory_.last_outside_c && memory_.last_is_of_boiler && !has(Mistake::CurveGivesUp);
        if (outside.value_c || !goes_on) {
            return outside.value_c;
        }
        const bool is_young = elapsed_ms(input.now_ms, memory_.last_outside_ms) <= kCurveHoldMs;
        return is_young || has(Mistake::OutsideLossIgnored) ? memory_.last_outside_c : std::optional{0.0F};
    }
    const std::uint32_t age_ms = elapsed_ms(input.now_ms, outside.since_ms);
    const std::uint32_t limit_ms = outside_limit_ms(memory_.outside_source);
    if (has(Mistake::CurveGivesUp) && age_ms > limit_ms) {
        return std::nullopt;
    }
    const bool hold = age_ms <= limit_ms + kCurveHoldMs || has(Mistake::OutsideLossIgnored);
    if (memory_.last_outside_c && hold) {
        return memory_.last_outside_c;
    }
    return age_ms > limit_ms ? std::optional{0.0F} : std::nullopt;
}

}  // namespace ot3::sim
