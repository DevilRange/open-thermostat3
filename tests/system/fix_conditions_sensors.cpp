#include <algorithm>
#include <bit>
#include <cmath>
#include <deque>
#include <optional>
#include <span>

#include "expectation.h"
#include "fix_conditions.h"
#include "fix_memory.h"
#include "uart_frame.h"

namespace ot3::sim {

namespace {

constexpr std::int64_t kPollMs = 12 * kSecondMs;    // a new value of the built-in sensor every 10 s
constexpr std::int64_t kReportMs = 25 * kSecondMs;  // a report of the external sensor at least every 20 s
constexpr std::int64_t kOldPushedLimitMs = 120 * kSecondMs;

bool is_wired(RoomSource source) {
    return source == RoomSource::Builtin || source == RoomSource::External;
}

bool lacks_value(const SourceTruth& source) {
    return source.pending || !source.has_value;
}

/// A sensor that nobody looks at may differ, but that must not show.
bool uses(const Truth& truth, RoomSource room, OutsideSource outside) {
    return truth.settings.room_source == room || truth.settings.outside_source == outside;
}

bool uses_external(const Truth& truth) {
    return uses(truth, RoomSource::External, OutsideSource::External);
}

bool uses_pushed(const Truth& truth) {
    return uses(truth, RoomSource::Pushed, OutsideSource::Pushed);
}

/// Finds the temperatures that the STM32 reports among the bytes of the UART.
class ExternalReports {
public:
    std::optional<double> in(const StepInput& input) {
        std::optional<double> report;
        for (const std::uint8_t byte : input.from_stm32) {
            const std::optional<UartFrame> frame = reader_.push(byte);
            constexpr std::size_t kBegin = 4;  // after the status word
            if (frame && frame->id == frame_id::kSensors && frame->payload.size() >= kBegin + 4) {
                const std::span<const std::uint8_t> payload{frame->payload};
                const std::uint32_t bits = from_little_endian(payload.subspan<kBegin, 4>());
                report = static_cast<double>(std::bit_cast<float>(bits));
            }
        }
        return report;
    }

private:
    FrameReader reader_;
};

/// The values pushed for one purpose, room or outside: is the last one a jump, more than 50 % or more than 10 K?
class PushedJump {
public:
    enum class Kind : std::uint8_t { None, ByOneRule, ByBoth };

    Kind update(const std::optional<float>& pushed) {
        if (!pushed) {
            return kind_;
        }
        const auto value_c = static_cast<double>(*pushed);
        const bool may_be = is_far(accepted_c_, value_c, kNearly) || is_far(last_c_, value_c, kNearly);
        const bool by_both = by_both_rules(accepted_c_, value_c) && by_both_rules(last_c_, value_c);
        kind_ = by_both ? Kind::ByBoth : (may_be ? Kind::ByOneRule : Kind::None);
        last_c_ = value_c;
        if (!may_be) {
            accepted_c_ = value_c;
        }
        return kind_;
    }

private:
    static constexpr double kNearly = 0.98;
    static constexpr double kSurely = 1.02;
    static constexpr double kTenK = 10.0;
    static constexpr double kHalf = 0.5;

    static double change_k(const std::optional<double>& reference_c, double value_c) {
        return reference_c ? std::abs(value_c - *reference_c) : 0.0;
    }
    static bool is_far(const std::optional<double>& reference_c, double value_c, double share) {
        const double change = change_k(reference_c, value_c);
        return change > share * kTenK || change > share * kHalf * std::abs(reference_c.value_or(0.0));
    }
    static bool by_both_rules(const std::optional<double>& reference_c, double value_c) {
        const double reference = reference_c.value_or(0.0);
        // The original takes every change from a value below 1 degree.
        return reference >= kSurely && change_k(reference_c, value_c) > kSurely * std::max(kTenK, kHalf * reference);
    }

    std::optional<double> last_c_;
    std::optional<double> accepted_c_;
    Kind kind_ = Kind::None;
};

/// The time since the last pushed value that is no jump.
class PushedAge {
public:
    std::int64_t update(std::int64_t now_ms, const std::optional<float>& pushed, const SourceTruth& source) {
        const bool dropped = jump_.update(pushed) != PushedJump::Kind::None;
        accepted_ms_ = pushed && !dropped ? now_ms : accepted_ms_;
        return dropped ? now_ms - accepted_ms_ : source.silent_ms;
    }

private:
    PushedJump jump_;
    std::int64_t accepted_ms_ = 0;
};

/// Did a value stay within 0.1 K for an hour? Samples once a minute.
class SteadyHour {
public:
    bool update(std::int64_t now_ms, double value) {
        if (now_ms < next_ms_) {
            return is_steady_;
        }
        next_ms_ = now_ms + kMinuteMs;
        values_.push_back(value);
        constexpr std::size_t kNearlyAnHour = 45;  // the hour of the original starts at any time
        if (values_.size() > kNearlyAnHour) {
            values_.pop_front();
        }
        constexpr double kLittleMoreThanStepK = 0.15;
        const auto [lowest, highest] = std::ranges::minmax(values_);
        is_steady_ = is_steady_ || (values_.size() == kNearlyAnHour && highest - lowest < kLittleMoreThanStepK);
        return is_steady_;
    }

private:
    std::deque<double> values_;
    std::int64_t next_ms_ = 0;
    bool is_steady_ = false;
};

}  // namespace

Condition builtin_without_reading() {
    return [lately = Lately{2 * kPollMs}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        // After every start, too: the value from before is gone.
        const bool missing = truth.settings.room_source == RoomSource::Builtin &&
                             (lacks_value(truth.room) || truth.running_ms <= truth.tick_ms);
        return lately.update(truth.now_ms, missing);
    };
}

/// "Without a good value" also counts from a change of the source: the original shows the last value that this sensor
/// had, however old, until the next one.
Condition wired_sensor_silent() {
    return [](const Truth& truth, const ThermostatState& /*original*/) {
        const SourceTruth& room = truth.room;
        const SourceTruth& outside = truth.outside;
        const UserSettings& settings = truth.settings;
        const bool room_counts = is_wired(settings.room_source) || settings.room_source == RoomSource::Pushed;
        const bool room_fails = is_wired(settings.room_source) && room.silent_ms > room.limit_ms - kPollMs;
        const bool is_external = settings.outside_source == OutsideSource::External;
        const bool outside_counts = is_external || settings.outside_source == OutsideSource::Pushed;
        const bool outside_fails = is_external && outside.silent_ms > outside.limit_ms - kPollMs;
        return room_fails || outside_fails || (room_counts && lacks_value(room)) ||
               (outside_counts && lacks_value(outside));
    };
}

/// Read all the time, so the value is fresh at the moment when it becomes the source (F04).
Condition builtin_just_chosen() {
    return [lately = Lately{2 * kPollMs}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        const bool chosen = truth.settings.room_source == RoomSource::Builtin && lacks_value(truth.room);
        return lately.update(truth.now_ms, chosen);
    };
}

Condition builtin_after_wrap() {
    return [wrap = WrapWatch{}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        return wrap.update(truth) && truth.settings.room_source == RoomSource::Builtin;
    };
}

Condition external_reports_85() {
    return [reports = ExternalReports{}, lately = Lately{kReportMs}](const Truth& truth,
                                                                     const ThermostatState& /*original*/) mutable {
        constexpr double kPowerOnC = 85.0;
        return lately.update(truth.now_ms, reports.in(*truth.input) == kPowerOnC) && uses_external(truth);
    };
}

Condition external_jumps() {
    constexpr int kTolerated = 3;
    return
        [reports = ExternalReports{}, last_c = std::optional<double>{}, lately = Lately{(kTolerated + 1) * kReportMs}](
            const Truth& truth, const ThermostatState& /*original*/) mutable {
            constexpr double kThresholdK = 1.49;
            const std::optional<double> report = reports.in(*truth.input);
            const bool jump = report && last_c && std::abs(*report - *last_c) > kThresholdK;
            last_c = report ? report : last_c;
            return lately.update(truth.now_ms, jump) && uses_external(truth);
        };
}

Condition pushed_out_of_range() {
    return [room_c = 0.0, outside_c = 0.0](const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr double kLowestC = -40.0;
        constexpr double kHighestC = 85.0;
        room_c = static_cast<double>(truth.input->pushed_room_c.value_or(static_cast<float>(room_c)));
        outside_c = static_cast<double>(truth.input->pushed_outside_c.value_or(static_cast<float>(outside_c)));
        const bool good = std::min(room_c, outside_c) >= kLowestC && std::max(room_c, outside_c) <= kHighestC;
        return !good && uses_pushed(truth);
    };
}

/// If both rules call it a jump, both sides drop the value. Then only the age differs, and that shows when the original
/// takes the sensor for failed.
Condition pushed_breaks_filter() {
    return [broken = false](const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr float kOverflows = 1e30F;
        const float room_c = truth.input->pushed_room_c.value_or(0.0F);
        const float outside_c = truth.input->pushed_outside_c.value_or(0.0F);
        const bool breaks = std::max(std::abs(room_c), std::abs(outside_c)) > kOverflows && uses_pushed(truth);
        broken = truth.running_ms > 0 && (broken || breaks);
        return broken;
    };
}

Condition pushed_jumps() {
    using Kind = PushedJump::Kind;
    struct Watched {
        PushedJump jump;
        PushedAge age;
    };
    return [room = Watched{}, outside = Watched{}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        const auto acts = [&truth](Watched& watched, const std::optional<float>& pushed, const SourceTruth& source) {
            const Kind kind = watched.jump.update(pushed);
            const std::int64_t age_ms = watched.age.update(truth.now_ms, pushed, source);
            return kind == Kind::ByOneRule || (kind == Kind::ByBoth && age_ms > kOldPushedLimitMs - kPollMs);
        };
        const bool room_acts = acts(room, truth.input->pushed_room_c, truth.room);
        const bool outside_acts = acts(outside, truth.input->pushed_outside_c, truth.outside);
        return (truth.settings.room_source == RoomSource::Pushed && room_acts) ||
               (truth.settings.outside_source == OutsideSource::Pushed && outside_acts);
    };
}

/// The original does not count a value that it drops as a jump, so its two minutes go on.
Condition pushed_older_than_2_minutes() {
    return
        [room = PushedAge{}, outside = PushedAge{}](const Truth& truth, const ThermostatState& /*original*/) mutable {
            constexpr std::int64_t kOldMs = kOldPushedLimitMs - kPollMs;
            const std::int64_t room_ms = room.update(truth.now_ms, truth.input->pushed_room_c, truth.room);
            const std::int64_t outside_ms = outside.update(truth.now_ms, truth.input->pushed_outside_c, truth.outside);
            return (truth.settings.room_source == RoomSource::Pushed && room_ms > kOldMs) ||
                   (truth.settings.outside_source == OutsideSource::Pushed && outside_ms > kOldMs);
        };
}

Condition pushed_failure_ends() {
    return [at_zero = false](const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr std::int64_t kWrapMs = std::int64_t{1} << 32;
        const StepInput& input = *truth.input;
        const bool arrived = input.pushed_room_c || input.pushed_outside_c;
        at_zero = input.now_ms == 0 || (at_zero && !arrived);
        const auto fresh_again = [](const SourceTruth& source) {
            return source.silent_ms >= kWrapMs - kPollMs && (source.silent_ms + kPollMs) % kWrapMs < 3 * kMinuteMs;
        };
        const bool room = truth.settings.room_source == RoomSource::Pushed && fresh_again(truth.room);
        const bool outside = truth.settings.outside_source == OutsideSource::Pushed && fresh_again(truth.outside);
        return (at_zero && uses_pushed(truth)) || room || outside;
    };
}

/// With the vendor's weather service `truth.outside` is the boiler's value, but the original waits for the service: at
/// most 20 minutes for its first answer, if nothing disturbs it.
Condition outside_missing() {
    constexpr std::int64_t kFirstAnswerMs = 20 * kMinuteMs;
    return [lately = Lately{kFirstAnswerMs}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        const SourceTruth& outside = truth.outside;
        const bool asks_vendor = truth.settings.outside_source == OutsideSource::Diyless;
        const bool is_disturbed =
            truth.running_ms == 0 || !truth.knobs->is_on(Knob::Network) || truth.knobs->number(Knob::WeatherFault) != 0;
        const bool unanswered = lately.update(truth.now_ms, !asks_vendor || is_disturbed);
        if (asks_vendor) {
            return unanswered || lacks_value(outside);
        }
        return !uses_boiler_outside(truth.settings) &&
               (lacks_value(outside) || outside.silent_ms > outside.limit_ms - kPollMs);
    };
}

Condition boiler_value_lost() {
    // Or the original takes a value for lost that the boiler does send; most of these cases are other faults of its
    // own.
    return [](const Truth& truth, const ThermostatState& original) {
        return uses_boiler_outside(truth.settings) && truth.outside_is_of_boiler &&
               (!truth.outside.has_value || std::isnan(original.outside_c));
    };
}

Condition boiler_outside_zero() {
    return [](const Truth& truth, const ThermostatState& /*original*/) {
        constexpr double kSmallestStep = 1.0 / 256.0;
        return counts_boiler_outside(truth.settings) &&
               (lacks_value(truth.outside) || std::abs(truth.outside.value_c) < kSmallestStep ||
                truth.knobs->number(Knob::BoilerOutside) != 0);
    };
}

Condition vendor_weather_chosen() {
    return [](const Truth& truth, const ThermostatState& /*original*/) {
        return truth.settings.outside_source == OutsideSource::Diyless;
    };
}

/// The original blocks ID 27 at some time in the hour after that. As long as it has the value from before, both are
/// equal.
Condition boiler_outside_steady() {
    return [steady = SteadyHour{}, since_ms = std::int64_t{-1}, heard_c = 0.0](
               const Truth& truth, const ThermostatState& original) mutable {
        constexpr std::int64_t kBlockedAfterMs = 75 * kMinuteMs;
        constexpr double kSameK = 0.01;
        constexpr std::int64_t kSilentMs = 10 * kSecondMs;
        const bool sensor = truth.knobs->number(Knob::BoilerOutside) == 0;
        // While the boiler is away, the last value that it told stays the same.
        heard_c = truth.link_silent_ms > kSilentMs ? heard_c : (sensor ? truth.outside_c : 0.0);
        if (steady.update(truth.now_ms, heard_c) && since_ms < 0) {
            since_ms = truth.now_ms;
        }
        const bool has_value =
            std::abs(static_cast<double>(original.outside_c) - truth.outside.value_c) < kSameK;  // false if NaN
        const bool counts = uses_boiler_outside(truth.settings) && !has_value;
        return since_ms >= 0 && (counts || truth.now_ms - since_ms < kBlockedAfterMs);
    };
}

}  // namespace ot3::sim
