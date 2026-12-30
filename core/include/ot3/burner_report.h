#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

/// What burner protection (F05) tells of itself: when it acts, how long and why. Page, screen, MQTT and log get copies
/// of one report and only turn it into their words. The control never reads any of it.
namespace ot3::control {

enum class BurnerPhase : std::uint8_t {
    Ready,    ///< nothing is held back, or nothing that is worth showing
    Resting,  ///< after a burn
    Waiting,  ///< until the PID asks for a little more
    SteppedAside,
};

/// Why a pause began.
enum class PauseReason : std::uint8_t { LastBurn, LowDemand };

/// Who ended the burn before the pause: the boiler, if heat was still requested when the flame went off.
enum class BurnEnd : std::uint8_t { Boiler, Thermostat };

/// What BurnerReport::until_s is.
enum class PauseUntil : std::uint8_t { EndOfRest, TimeLimit };

enum class PauseEnd : std::uint8_t {
    RestOver,
    EnoughDemand,
    RoomTooCool,
    TargetRaised,
    NoDemand,
    TimeLimit,
    SafetyLimit,   ///< only possible through a fault in the rules
    SteppedAside,  ///< PauseRecord::aside says why
    SwitchedOff,
};

/// Why it steps aside, in the order in which the reasons count.
enum class AsideCase : std::uint8_t {
    None,
    HeatingOff,
    Hybrid,
    Calibration,
    ManualMode,
    NoAnswer,
    BoilerFault,
    HeatPump,
    RoomUnknown,
    BuiltinSensor,
    ColdRoom,
    EarlyStart,
    LimitsUnknown,
    TimeJump,
    TimeLimit,
    SafetyLimit,
    RoomCoolsTooFast,  ///< for 24 h; BurnerReport::aside_until_s is its end
};

/// Why many starts may remain.
enum class BurnerHint : std::uint8_t {
    None,
    WaterLimitTooLow,    ///< not given in this version: wrong too often (F05, `hint`)
    WaterNotWarmEnough,  ///< as above
    TargetRaisedOften,
    NoFlameReported,
};

/// The fixed words for all places. Automations compare them, so they never change. Empty for `None`.
[[nodiscard]] std::string_view text_of(BurnerPhase phase);
[[nodiscard]] std::string_view text_of(PauseReason reason);
[[nodiscard]] std::string_view text_of(BurnEnd end);
[[nodiscard]] std::string_view text_of(PauseUntil until);
[[nodiscard]] std::string_view text_of(PauseEnd end);
[[nodiscard]] std::string_view text_of(AsideCase aside);
[[nodiscard]] std::string_view text_of(BurnerHint hint);

/// Temperatures are kept in whole tenths of a degree, so that every place shows the same ones.
[[nodiscard]] constexpr float degrees(std::int16_t tenths_c) {
    constexpr float kTenthsPerDegree = 10.0F;
    return static_cast<float>(tenths_c) / kTenthsPerDegree;
}

/// A pause that is over.
struct PauseRecord {
    std::uint32_t start_s = 0;            ///< in the counter of BurnerReport::now_s
    std::uint16_t held_minutes = 0;       ///< how long heat was really held back
    std::uint16_t burn_minutes = 0;       ///< 0 = under 1 min; only with PauseReason::LastBurn, as `burn_ended_by`
    std::int16_t asks_tenths_c = 0;       ///< what the PID asked for at the start; only with the PID
    std::int16_t starts_at_tenths_c = 0;  ///< from which heat would have started; 0 = not the PID
    PauseReason reason = PauseReason::LowDemand;
    BurnEnd burn_ended_by = BurnEnd::Boiler;
    PauseEnd end = PauseEnd::RestOver;
    AsideCase aside = AsideCase::None;  ///< only with PauseEnd::SteppedAside
};

/// The pause that is running: fields that count only in the phases Resting and Waiting.
struct PauseNow {
    PauseReason reason = PauseReason::LowDemand;
    BurnEnd burn_ended_by = BurnEnd::Boiler;  ///< this and the next one only with PauseReason::LastBurn
    PauseUntil until_is = PauseUntil::EndOfRest;
    std::uint16_t burn_minutes = 0;  ///< 0 = under 1 min
    std::int16_t asks_tenths_c = 0;  ///< what the PID asks for now
    std::int16_t asked_at_start_tenths_c = 0;
    std::int16_t starts_at_tenths_c = 0;   ///< from which heat starts; 0 = not the PID, without the two before
    std::int16_t room_limit_tenths_c = 0;  ///< below this room temperature heat comes back at once
    std::uint32_t until_s = 0;             ///< the one time: the latest end as things stand now
    std::uint32_t rest_until_s = 0;        ///< end of the rest, only in the phase Resting
};

/// Sums of the last 24 hours, renewed once an hour. Hot water does not count.
struct BurnerDay {
    std::uint8_t hours = 0;  ///< so many are in the numbers; 0 in the first hour after the start
    std::uint16_t pauses = 0;
    std::uint16_t paused_minutes = 0;
    std::uint16_t heating_starts = 0;
    std::uint16_t burn_average_minutes = 0;  ///< only if there was a start
};

/// All times are whole seconds since the start of the thermostat, in a counter of their own; `now_s` is the present.
struct BurnerReport {
    static constexpr std::size_t kMostPauses = 10;

    bool is_on = false;  ///< the setting `burnerProt`. If not, nothing of this is shown anywhere
    BurnerPhase phase = BurnerPhase::Ready;
    AsideCase aside = AsideCase::None;  ///< `stepped_aside_because`, only in the phase SteppedAside
    BurnerHint hint = BurnerHint::None;
    std::uint8_t cap_c = 0;  ///< only with BurnerHint::WaterLimitTooLow, so always 0 in this version
    std::uint8_t pause_count = 0;
    std::uint32_t now_s = 0;
    std::uint32_t since_s = 0;  ///< start of the pause, or of stepping aside without a break; not in the phase Ready
    std::uint32_t aside_until_s = 0;  ///< only with AsideCase::RoomCoolsTooFast: then it acts again
    PauseNow pause;
    BurnerDay day;
    std::array<PauseRecord, kMostPauses> pauses{};  ///< the newest first, so [0] has `last_end` and `last_minutes`
};

/// Whether there is a pause to show: Resting or Waiting, and its end is still to come. The phase can outlive the end by
/// a gap of 2 min in the demand; nothing is held back then, so every place shows the phase Ready.
[[nodiscard]] bool is_paused(const BurnerReport& report);

/// Those of BurnerReport::pauses that are filled. Points into the report, so do not call it on a temporary one and keep
/// the result.
[[nodiscard]] inline std::span<const PauseRecord> last_pauses(const BurnerReport& report) {
    return std::span(report.pauses).first(report.pause_count);
}

/// Minutes until BurnerReport::pause.until_s, for screen and log: rounded up and never 0. Only in the phases Resting
/// and Waiting.
[[nodiscard]] std::uint32_t minutes_left(const BurnerReport& report);

}  // namespace ot3::control
