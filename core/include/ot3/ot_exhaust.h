#pragma once

#include <cstdint>
#include <optional>

#include "ot3/ot_boiler.h"
#include "ot3/ot_frame.h"

namespace ot3::link {

/// Finds out in which of two number formats this boiler sends its exhaust temperature, ID 33 (F02): whole degrees, as
/// the standard says, or with 8 bits behind the point, like its other temperatures. The proofs and their reasons are in
/// docs/features/F02-exhaust-temperature-format.md. For display only: nothing in the control reads the value.
class ExhaustFormatFinder {
public:
    /// The user's switch, `exhaustOther`. Moving it forgets what was found.
    void enable(bool on, BoilerModel& boiler);

    /// An accepted answer that `boiler` has already taken. `was_lost`: the boiler was lost until this answer.
    void on_answer(std::uint32_t now_ms, const Frame& answer, bool was_lost, BoilerModel& boiler);

private:
    void follow_flame(std::uint32_t now_ms, bool is_burning);
    void judge(std::uint32_t now_ms, BoilerModel& boiler);
    void look_for_other_format(BoilerModel& boiler);

    std::optional<std::uint32_t> burning_since_ms_;
    bool has_burnt_long_ = false;  ///< in this burn; kept, because the counter wraps while a flame burns on
    ExhaustFormat last_proof_ = ExhaustFormat::Unknown;
};

/// The exhaust temperature that page and MQTT tell, in whole degrees; empty: no value. With the switch off it is the
/// boiler's number, as in the original, but nothing while the boiler has not told one (docs/design-decisions.md, 83).
[[nodiscard]] std::optional<std::int16_t> told_exhaust_c(const BoilerModel& boiler, bool is_lost);

}  // namespace ot3::link
