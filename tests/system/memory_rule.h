#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "burner_memory.h"
#include "follower.h"
#include "level.h"
#include "recent_range.h"
#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// The three fixes that change what a thermostat remembers. Only where one is off on purpose the way of the original is
/// expected. The comparison of the fix itself, and every run with all fixes, demands the right one.
struct MemoryFixes {
    /// B03: the room from the first value on. In the original the filter starts at 0 with the built-in sensor and is
    /// there after some minutes.
    bool room_begins_right = true;
    /// B186 (spec 04, H9): after more than 4 h without an outside value the long mean catches up at once.
    bool mean_catches_up = true;
    /// B72 (spec 04, H3): see TrimNote. For the comparison of two sides.
    bool trim_waits = true;
};
constexpr MemoryFixes kOriginalMemory{.room_begins_right = false, .mean_catches_up = false, .trim_waits = false};

/// The comparison of two runs explains differences by what each side says that it remembers: room, outside, integral,
/// and what Hybrid has learned. Here all of that is computed along from what the thermostat really got (spec 04, 4.2,
/// 4.4, 4.6, 4.7, 4.9, 4.10, 4.12 and 4.13; spec 01, 4.5 for the integral of the PID), so that nobody can explain a
/// fault by a wrong memory.
class MemoryRule {
public:
    explicit MemoryRule(const MemoryFixes& fixes = {}) : fixes_(fixes) {}

    /// To be called in every tick. Empty if it can have come about in this way. `rests`: burner protection holds
    /// heating back now, and it may (BurnerRest).
    [[nodiscard]] std::string check(const Truth& truth, const ThermostatState& state, bool rests);

private:
    struct OutsideFilters {
        double first_c = 0.0;
        double second_c = 0.0;
        double mean_c = 0.0;
        std::int64_t caught_up_ms = -kForeverMs;  // B186
        double before_that_c = 0.0;
        double shown_short_c = 0.0;  // by Hybrid, in the tick before
        double shown_long_c = 0.0;
    };

    [[nodiscard]] std::string check_inputs(const Truth& truth, const ThermostatState& state) const;
    [[nodiscard]] std::string check_integral(const Truth& truth, const ThermostatState& state, bool rests);
    [[nodiscard]] std::string check_pid_output(const Truth& truth, const ThermostatState& state, bool rests);
    [[nodiscard]] std::string check_outside(const Truth& truth, const ThermostatState& state) const;
    [[nodiscard]] std::string check_trim(const Truth& truth, const ThermostatState& state);
    [[nodiscard]] bool is_preset(const Truth& truth, const ThermostatState& state) const;
    [[nodiscard]] std::string check_design(const Truth& truth, const ThermostatState& state);
    [[nodiscard]] bool is_nightly_step(const Truth& truth, double move_k) const;
    void add_night(const Truth& truth, const ThermostatState& state);
    [[nodiscard]] bool begin_filters(std::int64_t now_ms, double short_c, double long_c);
    void follow_outside(const Truth& truth, double outside_c, double long_c);
    [[nodiscard]] std::string keep_filters(const Truth& truth, const ThermostatState& state, bool asked);
    void begin_after_start(const Truth& truth, const ThermostatState& state);
    void note_events(const Truth& truth, const ThermostatState& state, bool begins);
    [[nodiscard]] std::string check_start(const ThermostatState& state) const;
    void remember(const Truth& truth, const ThermostatState& state);

    MemoryFixes fixes_;
    Follower integral_{0.5};
    double integral_step_c_ = 0.0;  // that the room gave in the tick before
    Duration output_is_wrong_;
    Duration pid_decides_;
    std::optional<OutsideFilters> filters_;
    std::optional<Temperatures> outside_came_;  // all since the start
    std::int64_t outside_ms_ = 0;               // the last value in the filters
    Follower trim_{0.3};
    Follower design_{0.2};
    Follower assist_{0.2};
    BurnerMemory burner_;
    std::int64_t event_ms_ = 0;  // that lets the trim be set anew: another target, the outside value is back, a start
    std::int64_t asked_anew_ms_ = -kForeverMs;  // with another target, or after a pause
    double demand_before_c_ = 0.0;
    double gain_before_ = 1.0;
    bool demand_is_known_ = false;
    float target_c_ = 0.0F;
    std::int64_t target_ms_ = -kForeverMs;
    bool was_asked_ = false;
    bool was_on_fallback_ = false;
    bool has_started_ = false;
    std::int64_t running_ms_ = 0;
    double night_sum_ = 0.0;  // of the trim x seconds
    double night_s_ = 0.0;
    std::int64_t nightly_step_ms_ = -kForeverMs;
    int hour_ = -1;
    RecentRange kept_trim_k_;  // what a restart can bring back; empty = never run before
    RecentRange kept_design_c_;
};

}  // namespace ot3::sim
