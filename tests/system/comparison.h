#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "simulation.h"

namespace ot3::sim {

/// "Equal again": how long after the end of the condition. Only the integral of the PID and what Hybrid remembers may
/// stay different for ever. Then the flow setpoint may differ by as much and no more.
struct EqualAgain {
    std::int64_t room_ms = 0;                     ///< the filtered room temperature
    std::int64_t output_ms = 0;                   ///< heating, flow setpoint, hot water and the failure states
    std::int64_t line_ms = 0;                     ///< the last word of each ID
    std::optional<std::int64_t> integral_ms = 0;  ///< of the PID. Empty = never, by design
    bool hybrid_stays_different = false;          ///< what Hybrid has learned, and its slow outside filter
};

/// What a fix can change while its condition holds and until both sides have to be equal again. Everything else has to
/// be equal in that time, too.
struct MayDiffer {
    bool room = false;      ///< the room temperature that the control uses, and whether the sensor counts as failed
    bool output = false;    ///< heating and flow setpoint, only with the algorithms in `touches`
    bool integral = false;  ///< of the PID
    bool flags = false;     ///< hot water, cooling, link lost
    bool line = false;      ///< the words of all other IDs
};

/// Algorithms whose output a fix can change.
struct Touches {
    bool pid = false;
    bool curve = false;
    bool constant_flow = false;
    bool hybrid = false;

    [[nodiscard]] bool has(Algorithm algorithm) const;
};

/// One correction as a test: when a fix may act, and when both runs must be equal again.
struct FixNote {
    std::string name;
    /// "When": true while the condition holds. Sees the original's side.
    std::function<bool(const Truth&, const ThermostatState&)> may_act;
    EqualAgain equal_again;
    MayDiffer may_differ{.room = true, .output = true, .integral = true, .flags = true, .line = true};
    Touches touches{.pid = true, .curve = true, .constant_flow = true, .hybrid = true};
    MemoryFixes memory{};  ///< of the fixed side
    MemoryFixes original_memory = kOriginalMemory;
};

/// The same time for all aspects.
[[nodiscard]] EqualAgain all_equal_after(std::int64_t ms);

enum class Rooms : std::uint8_t {
    /// Each thermostat heats its own copy of the house. For side effects before the condition and for the rules. The
    /// walls stay different for days, so "equal again" is not looked at.
    Own,
    Shared,  ///< both feel the room of the original: shows what is left in the controller, not in the walls
};

struct Difference {
    std::int64_t at_ms = 0;
    std::string text;
};

enum class Outcome : std::uint8_t {
    Passed,
    Failed,
    Uncovers,  ///< a rule is newly broken, but by another fault of the original that did not show before: see FixResult
    NoEffect,  ///< the condition cannot come true in this house, and there was no difference in any run, as it must be
    Harmless,  ///< nothing wrong, but no run showed what it is good for: the original broke no rule that it keeps
    NotTested,  ///< nothing wrong, but the condition was never true, or the run was too short for "equal again"
};

struct Comparison {
    std::optional<Difference> side_effect;      ///< a difference before the fix may act
    std::optional<Difference> not_equal_again;  ///< still different after the time in the note
    std::vector<Violation> new_violations;      ///< the fixed run breaks a rule while the original does not
    /// Both break it at that time. That is a failure, too, unless someone proves that another known fault of the
    /// original does it (known_faults.h).
    std::vector<Violation> kept_violations;
    bool acted = false;             ///< the condition was true at least once
    bool differed = false;          ///< the runs differed at least once
    bool cured = false;             ///< the original breaks a rule at a time when the fixed run does not
    bool equal_again_seen = false;  ///< the run was long enough after the condition to look at all aspects
    /// For so long, for each algorithm in which the condition was true before.
    std::array<std::int64_t, 4> looked_at_ms{};
    Summary original;
    Summary fixed;

    /// All rules that the fixed run breaks.
    [[nodiscard]] std::vector<Violation> broken() const;
    [[nodiscard]] Outcome outcome() const;
};

/// Runs both thermostats with the same input and compares them in every tick (decision 0006, point 2). Every task sees
/// the same time.
[[nodiscard]] Comparison compare(const Scenario& scenario, const MakeThermostat& original, const MakeThermostat& fixed,
                                 const FixNote& note, Rooms rooms);

/// The same for several fixed ones at once. The original runs only once.
[[nodiscard]] std::vector<Comparison> compare_all(const Scenario& scenario, const MakeThermostat& original,
                                                  std::span<const MakeThermostat> fixed, const FixNote& note,
                                                  Rooms rooms);

[[nodiscard]] std::string text_of(const Comparison& comparison);

}  // namespace ot3::sim
