#pragma once

#include <array>
#include <map>
#include <span>
#include <string>

#include "comparison.h"
#include "explained.h"
#include "fix_memory.h"
#include "level.h"
#include "pulses.h"
#include "trim_note.h"

namespace ot3::sim {

/// Looks at two runs in every tick and judges their differences (see comparison.h).
class Judge {
public:
    Judge(const FixNote& note, Rooms rooms)
        : note_(note),
          rooms_(rooms),
          original_trim_(note.original_memory.trim_waits),
          fixed_trim_(note.memory.trim_waits) {}

    void look(const Simulation& original, const Simulation& fixed, Comparison& result);

private:
    /// What one side has sent last with each ID that tells something: ID 0 and all writes.
    class Line {
    public:
        void take(const Truth& truth);
        /// Empty if both say the same, but for `explained_bits` of ID 0.
        [[nodiscard]] std::string difference_from(const Line& other, std::int64_t now_ms,
                                                  std::uint16_t explained_bits) const;

    private:
        struct Sent {
            std::int64_t at_ms = 0;
            std::uint16_t data = 0;
        };
        std::map<std::uint8_t, Sent> words_;
    };

    /// What the notes of the fix allow to stay different, and only where it is part of the output.
    struct Stays {
        bool integral = false;
        bool hybrid = false;
    };

    void look_again(const Simulation& original, const Simulation& fixed, Comparison& result);
    [[nodiscard]] bool is_due(std::int64_t after_ms) const { return quiet_ms_ > after_ms; }
    /// What the fix cannot change is looked at all the time.
    [[nodiscard]] bool is_judged(bool may_differ, std::int64_t after_ms) const {
        return is_due(after_ms) || (acted_ && !may_differ);
    }
    [[nodiscard]] bool output_is_judged(const Truth& truth) const {
        return is_judged(note_.may_differ.output && note_.touches.has(truth.settings.algorithm),
                         note_.equal_again.output_ms);
    }
    [[nodiscard]] bool heats_more_or_less(const Simulation& original, const Simulation& fixed, bool due);
    [[nodiscard]] bool may_shift(const Truth& truth, const ThermostatState& left, const ThermostatState& right);
    [[nodiscard]] std::string room_difference(const ThermostatState& left, const ThermostatState& right) const;
    [[nodiscard]] bool pulses_are_as_hot(const Simulation& original, const Simulation& fixed) const;
    [[nodiscard]] std::string output_difference(const Simulation& original, const Simulation& fixed);
    [[nodiscard]] bool other_heat(const Simulation& original, const Simulation& fixed, const Stays& stays);
    [[nodiscard]] std::string trim_difference(const Truth& truth, const ThermostatState& left,
                                              const ThermostatState& right);
    [[nodiscard]] double start_apart(const Simulation& original, const Simulation& fixed);
    [[nodiscard]] std::string integral_difference(const Truth& truth, const ThermostatState& left,
                                                  const ThermostatState& right);
    [[nodiscard]] std::string line_difference(const Truth& truth, const ThermostatState& left,
                                              const ThermostatState& right);

    FixNote note_;  // its condition remembers what was, so every judge has its own
    Rooms rooms_;
    Duration quiet_;
    std::int64_t quiet_ms_ = 0;
    bool acted_ = false;
    std::array<bool, 4> acted_with_{};
    Line original_line_;
    Line fixed_line_;
    Level other_flags_{kDrain};
    Level other_output_{kLongDrain};
    Level other_times_{1.0};  // more than half of the time
    Level other_pulses_{kLongDrain};
    Lately other_phase_{kRampMs};
    FallbackApart fallback_apart_;
    StageLag stage_lag_;
    double water_apart_k_ = 0.0;     // of the two boilers, when they last began to heat
    std::int64_t both_heat_ms_ = 0;  // for so long
    PulsingBurner original_burner_;
    PulsingBurner fixed_burner_;
    HeatingBalance balance_;
    TrimNote original_trim_;
    TrimNote fixed_trim_;
    double trim_apart_k_ = 0.0;
    double trim_grown_k_ = 0.0;  // while both were in the same phase
    bool had_same_phase_ = false;
    float target_c_ = 0.0F;
    std::int64_t set_anew_ms_ = -kForeverMs;
    Level other_line_{kDrain};
    std::optional<double> integral_apart_k_;  // when the room had become equal again; may only shrink
    double integral_last_k_ = 0.0;
    double integral_kept_k_ = 0.0;  // before the last restart

    static constexpr double kDrain = 0.1;
    static constexpr double kLongDrain = 0.05;               // a short pause again and again counts, too
    static constexpr std::int64_t kRampMs = 30 * kMinuteMs;  // Hybrid raises the flow slowly (spec 04, 4.10, step 11)
};

}  // namespace ot3::sim
