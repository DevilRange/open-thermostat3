#pragma once

#include <cstdint>
#include <optional>

#include "ot3/deviations.h"
#include "ot3/ot_adapter.h"
#include "ot3/ot_boiler.h"
#include "ot3/ot_capability.h"
#include "ot3/ot_dhw_boost.h"
#include "ot3/ot_errors.h"
#include "ot3/ot_exhaust.h"
#include "ot3/ot_health.h"
#include "ot3/ot_ignored_words.h"
#include "ot3/ot_presence.h"
#include "ot3/ot_requests.h"
#include "ot3/ot_room_target.h"
#include "ot3/ot_schedule.h"
#include "ot3/ot_setpoint_writers.h"
#include "ot3/ot_time.h"
#include "ot3/ot_traffic.h"
#include "ot3/stm_messages.h"

namespace ot3::link {

inline constexpr std::uint8_t kDefaultMasterId = 255;
inline constexpr std::uint8_t kFullModulationPercent = 100;
inline constexpr float kDefaultDhwSetpointC = 60.0F;

/// Settings that the link uses itself.
struct LinkSettings {
    std::uint8_t master_id = kDefaultMasterId;
    std::uint8_t max_ch_setpoint_c = 0;  ///< the user's, `ch_max` in the spec; 0 = none
    std::uint8_t max_modulation_percent = kFullModulationPercent;
    bool repeat_max_modulation = false;  ///< send ID 14 for ever instead of three times
    float dhw_setpoint_c =
        kDefaultDhwSetpointC;           ///< replaced by the boiler's own value when it answers a read of ID 56
    bool finds_exhaust_format = false;  ///< F02
};

/// The whole state of the OpenTherm manager. The OpenTherm task alone owns it and makes every call below, also
/// handle_answer(); answers of the STM32 and orders of other tasks reach that task only through a queue. In the
/// original the receive path writes the deadline while the task checks it, which can end the traffic for good (B131).
/// In each pass: begin_pass(), then the control step that it asks for, then exchange().
struct OpenThermLink {
    Deviations deviations;
    LinkSettings settings;
    BoilerModel boiler;
    BoilerPresence presence;
    BoilerPresence status;  ///< the same for the answers of ID 0 alone: lost after 30 s, for burner protection (F05)
    CapabilityMap capabilities;
    HealthCheck health;
    ExhaustFormatFinder exhaust_format;
    RoomTarget room_target;
    DhwBoost dhw_boost;
    DhwSetpointWriter dhw_setpoint;
    ChLimitWriter ch_limit;
    ExchangeStatistics statistics;
    LinkAdapter adapter;
    Schedule schedule;
    RequestHistory history;
    RepeatTimer repeat;
    IgnoredWords ignored_words;
    LogClock log_clock;
    /// Sent again after a failure. The start value is a status request with everything off (ID 0): the original sends
    /// it if a failure is reported before the first word.
    std::uint32_t last_word = 0;
    std::uint32_t last_control_ms = 0;
};

[[nodiscard]] OpenThermLink make_link(std::uint32_t now_ms, const Deviations& deviations = {});

/// Call when any setting has changed. Also takes the hot-water setpoint back from the boiler's value.
void apply_settings(OpenThermLink& link, const LinkSettings& settings);

/// At start-up, with what was stored before. Without it the link learns everything again.
void load_capabilities(OpenThermLink& link, const CapabilityRecord& stored);

/// Once per hour: what to store in place of `stored`. If the boiler has been replaced,
/// everything learned about the old one is forgotten (spec 02, 4.7).
[[nodiscard]] CapabilityRecord hourly_capability_record(OpenThermLink& link, const CapabilityRecord& stored);

/// ID 14 only: for the calibration and "maximum modulation 0" of spec 04b, which change it for a while.
void set_max_modulation(OpenThermLink& link, std::uint8_t percent, bool repeat);

/// What the caller has to run between begin_pass() and exchange().
enum class ControlWork : std::uint8_t {
    None,
    CoolingOnly,  ///< the room temperature is unknown: only the cooling step, with the old filtered value
    Full,         ///< the whole control pass of spec 01
};

struct PassInput {
    float own_setpoint_c = 0.0F;  ///< the user's room setpoint, NaN = unknown
    bool room_known = false;      ///< there is a room temperature
    bool calibrating = false;     ///< calibration of spec 04b is running
};

/// First half of a pass (spec 02, 4.5, steps 1 and 2): room target, time of the control pass, health check.
[[nodiscard]] ControlWork begin_pass(OpenThermLink& link, std::uint32_t now_ms, const PassInput& input);

struct PassResult {
    std::optional<TrafficEntry> sent;  ///< word to hand to the STM32 now, see encode_opentherm_request()
    std::uint32_t sleep_ms = 0;        ///< until the next pass; an answer does not have to wake the task
    bool stm32_timed_out = false;      ///< "No OT response from STM"
};

/// Second half of a pass (spec 02, 4.5, steps 3 and 4): the next word, if one may be sent.
[[nodiscard]] PassResult exchange(OpenThermLink& link, std::uint32_t now_ms, const ControlRequest& request);

struct AnswerResult {
    TrafficEntry received;
    bool accepted = false;
    bool store_outside_was_not_zero = false;  ///< store this one bit of CapabilityRecord now, as true
    bool ch_limits_answered = false;          ///< the control has to set its upper limit again (spec 01, 4.5 and 4.8)
};

/// An answer of the STM32, from the queue. `now_ms` is the time of its arrival. In any order with the passes.
[[nodiscard]] AnswerResult handle_answer(OpenThermLink& link, std::uint32_t now_ms, const OpenThermAnswer& answer);

/// The word for a data ID in the present state. Not const: some IDs count how often they are sent.
[[nodiscard]] std::uint32_t build_word_for(OpenThermLink& link, std::uint8_t id, std::uint32_t now_ms,
                                           const ControlRequest& request);

}  // namespace ot3::link
