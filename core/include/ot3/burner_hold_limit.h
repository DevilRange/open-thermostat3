#pragma once

#include <cstdint>

#include "ot3/burner_report.h"

namespace ot3::control {

/// The hard limit of burner protection (F05). It works on the answer of the rules only and knows nothing else of them,
/// so it holds even if they are wrong: heat is never held back for more than 60 minutes, nor for more than 3 minutes
/// while the room is too cool. Afterwards heat is left alone for a while. It counts spans of time and keeps no marks,
/// so nothing can come back when the millisecond counter wraps. It also keeps the day after "A room that cools too
/// fast", which can only let more heat through.
class HoldLimit {
public:
    struct Pass {
        std::uint32_t step_ms = 0;  ///< since the last pass
        bool heat_wanted = false;
        bool wants_hold = false;   ///< the answer of the rules
        bool is_too_cool = false;  ///< the comfort limit is reached
    };

    /// At the start of every pass: time goes on while heat is left alone.
    void count_down(std::uint32_t step_ms);
    /// The room cools too fast: heat is left alone for 24 hours from this pass on.
    void begin_day_aside();
    /// AsideCase::TimeLimit, ::SafetyLimit or ::RoomCoolsTooFast while heat is left alone, otherwise ::None.
    [[nodiscard]] AsideCase aside() const { return aside_; }
    [[nodiscard]] std::uint32_t aside_left_ms() const { return aside_ms_; }

    /// Then once with the answer of the rules, also if they were not asked. Returns the answer that counts.
    [[nodiscard]] bool allows(const Pass& pass);

    /// Time until it gives heat back if heat is held back from now on.
    [[nodiscard]] std::uint32_t left_ms() const;

private:
    void leave_alone(AsideCase why, std::uint32_t duration_ms);

    std::uint32_t held_ms_ = 0;
    std::uint32_t gap_ms_ = 0;    ///< without heat wanted since the last pass that wanted some
    std::uint32_t cold_ms_ = 0;   ///< the part of `held_ms_` with a room that is too cool
    std::uint32_t aside_ms_ = 0;  ///< still to come
    AsideCase aside_ = AsideCase::None;
};

}  // namespace ot3::control
