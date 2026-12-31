#pragma once

#include <cstdint>
#include <optional>

namespace ot3::link {

/// Limits that hold until the boiler tells its own (spec 02, section 3), whole degrees.
inline constexpr std::uint8_t kAssumedChUpperC = 80;
inline constexpr std::uint8_t kAssumedChLowerC = 30;
inline constexpr std::uint8_t kAssumedDhwUpperC = 70;
inline constexpr std::uint8_t kAssumedDhwLowerC = 30;

/// Whether there is a value to show and to use.
enum class ValueState : std::uint8_t {
    NeverSent,
    Valid,
    NoValue,  ///< the boiler answered DATA-INVALID; until its next good answer
};

/// A measured value. The number is 0 while there is none, as in the original; ask `state` before using it.
struct BoilerValue {
    float value = 0.0F;
    ValueState state = ValueState::NeverSent;
};

/// How the boiler sends its exhaust temperature, see ExhaustFormatFinder.
enum class ExhaustFormat : std::uint8_t {
    AsSent,    ///< the user's switch is off: nobody asks, the number is told as it comes
    Unknown,   ///< not found out yet
    Standard,  ///< whole degrees
    Fraction,  ///< with 8 bits behind the point
};

/// What page, screen and MQTT tell of it: not a number before the first answer, where the original tells 0
/// (docs/design-decisions.md, 83), and after DATA-INVALID (B80). For reports only; the control asks `state`.
[[nodiscard]] float told_number(const BoilerValue& from);

/// Range of the hot-water setpoint, whole degrees.
struct DhwRange {
    std::uint8_t lower_c = 0;
    std::uint8_t upper_c = 0;
};

/// What the boiler has told us. The start values hold until it answers (spec 02, section 3). Values are stored as they
/// come, without a plausibility check, except where evaluate_answer() says so.
struct BoilerModel {
    // ID 0
    bool fault = false;
    bool ch_active = false;
    bool dhw_active = false;
    bool flame = false;
    bool cooling_active = false;
    bool ch2_active = false;
    bool diagnostic = false;
    std::optional<std::uint8_t> last_status;  ///< the bits above change only when two answers in a row are equal

    // measured values
    BoilerValue flow_c;
    BoilerValue return_c;
    BoilerValue dhw_c;
    BoilerValue dhw2_c;
    BoilerValue outside_c;
    BoilerValue pressure_bar;
    /// This boiler has once sent an outside temperature other than 0.0, so it has a sensor. Boilers without one may
    /// answer 0.0 for ever (spec 01, 8.4). Kept over restarts, see CapabilityRecord.
    bool outside_was_not_zero = false;
    std::int16_t exhaust_c = 0;     ///< the number as the boiler sends it; ask told_exhaust_c() for the temperature
    bool exhaust_is_known = false;  ///< it has answered, and not DATA-INVALID the last time
    ExhaustFormat exhaust_format = ExhaustFormat::AsSent;
    bool exhaust_needs_switch = false;  ///< the user's switch is off, but the numbers have the other format
    std::uint8_t modulation_percent = 0;
    std::uint16_t burner_starts = 0;
    std::uint16_t burner_hours = 0;
    bool burner_starts_are_known = false;  ///< the boiler has answered, also with 0; for reports only
    bool burner_hours_are_known = false;   ///< the same

    // ID 5
    std::uint8_t fault_flags = 0;
    std::uint8_t oem_fault = 0;

    // limits, whole degrees
    std::uint8_t max_ch_setpoint_c = kAssumedChUpperC;  ///< ID 57, `max_tset` in the spec
    bool max_ch_setpoint_is_known = false;              ///< the boiler has told it; for reports only
    std::uint8_t ch_upper_c = kAssumedChUpperC;         ///< ID 49, like the next one
    bool ch_upper_is_known = false;                     ///< the boiler has told it; for reports only
    std::uint8_t ch_lower_c = kAssumedChLowerC;
    std::uint8_t dhw_upper_c = kAssumedDhwUpperC;
    std::uint8_t dhw_lower_c = kAssumedDhwLowerC;
    bool dhw_range_is_known = false;  ///< the boiler has told a range that can be true (B146); never in the original
    std::uint8_t capacity_kw = 0;
    std::uint8_t min_modulation_percent = 0;

    // ID 3
    bool dhw_present = true;
    bool on_off_only = false;  ///< `control_type` in the spec
    bool cooling_supported = false;
    bool dhw_storage_tank = false;  ///< `dhw_config` in the spec
    bool low_load = false;
    std::uint8_t member_id = 0;

    // ID 6
    bool dhw_setpoint_writable = true;
    bool max_ch_setpoint_writable = true;

    // IDs 125 and 127
    float protocol_version = 0.0F;
    std::uint8_t product_type = 0;
};

// What page and MQTT tell of values that have a start value: nothing before the boiler has sent one.
[[nodiscard]] std::optional<std::uint8_t> told_max_ch_setpoint_c(const BoilerModel& boiler);
[[nodiscard]] std::optional<std::uint8_t> told_ch_upper_c(const BoilerModel& boiler);
[[nodiscard]] std::optional<std::uint16_t> told_burner_starts(const BoilerModel& boiler);
[[nodiscard]] std::optional<std::uint16_t> told_burner_hours(const BoilerModel& boiler);

/// Number under which the capability map of this boiler is stored; 0 = not known yet (spec 02, 4.7).
[[nodiscard]] std::uint16_t boiler_identity(const BoilerModel& boiler);

/// What the user can choose as hot-water setpoint at the screen and in Home Assistant, whatever the boiler takes.
inline constexpr DhwRange kDhwSetpointChoice = {.lower_c = 30, .upper_c = 80};

/// The same at the web page, `w_min` and `w_max` in spec 03c: as much of it as the boiler takes (B146).
[[nodiscard]] DhwRange dhw_setpoint_choice(const BoilerModel& boiler);

}  // namespace ot3::link
