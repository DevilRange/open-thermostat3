#pragma once

#include <cstdint>

#include "ot3/deviations.h"
#include "ot3/ot_boiler.h"
#include "ot3/ot_frame.h"

namespace ot3::link {

/// An answer counts as a sign of life if its parity is good and it is one of the four answer types (spec 02, 4.9).
/// Neither its data ID nor the status byte matters.
[[nodiscard]] bool is_accepted_answer(std::uint32_t word);

/// Takes the values of an accepted answer over into the model. IDs without a rule are ignored. The answers that change
/// the user's setpoints (IDs 9, 56 and 100) are not handled here but by the link.
void evaluate_answer(const Frame& answer, const Deviations& deviations, BoilerModel& boiler);

/// The bits of ID 0 that tell of the burner's work.
struct BurnBits {
    bool flame = false;
    bool ch_active = false;
    bool dhw_active = false;
};
/// A bit counts if it is confirmed or stands in the latest accepted answer, for burner protection (F05): a short tap
/// stands in one answer only.
[[nodiscard]] BurnBits burn_bits(const BoilerModel& boiler);

/// True for an outside temperature other than 0.0: this boiler has a sensor (B11).
[[nodiscard]] bool shows_outside_sensor(const Frame& answer);

/// True if the answer is one after which the control has to set its limits again (spec 02, 4.9 "PID limits").
[[nodiscard]] bool is_ch_limit_answer(const Frame& answer);

}  // namespace ot3::link
