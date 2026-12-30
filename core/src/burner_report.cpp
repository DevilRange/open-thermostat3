#include "ot3/burner_report.h"

namespace ot3::control {

namespace {

// In the order of the enumerations.
constexpr auto kPhases = std::to_array<std::string_view>({"ready", "resting", "waiting", "stepped aside"});
constexpr auto kReasons = std::to_array<std::string_view>({"last burn", "low demand"});
constexpr auto kBurnEnds = std::to_array<std::string_view>({"boiler", "thermostat"});
constexpr auto kUntils = std::to_array<std::string_view>({"end of rest", "time limit"});
constexpr auto kPauseEnds = std::to_array<std::string_view>({
    "rest over",
    "enough demand",
    "room too cool",
    "target raised",
    "no demand",
    "time limit",
    "safety limit",
    "stepped aside",
    "switched off",
});
constexpr auto kAsideCases = std::to_array<std::string_view>({
    "",
    "heating off",
    "Hybrid",
    "calibration",
    "manual mode",
    "no answer from the boiler",
    "boiler fault",
    "heat pump",
    "room temperature unknown",
    "built-in sensor stands in",
    "cold room",
    "early start",
    "limits unknown",
    "time jump",
    "after the time limit",
    "after the safety limit",
    "room cools too fast",
});
constexpr auto kHints = std::to_array<std::string_view>({
    "",
    "water limit too low",
    "water not warm enough",
    "target raised often",
    "no flame reported",
});
static_assert(kPhases.size() == static_cast<std::size_t>(BurnerPhase::SteppedAside) + 1);
static_assert(kPauseEnds.size() == static_cast<std::size_t>(PauseEnd::SwitchedOff) + 1);
static_assert(kAsideCases.size() == static_cast<std::size_t>(AsideCase::RoomCoolsTooFast) + 1);
static_assert(kHints.size() == static_cast<std::size_t>(BurnerHint::NoFlameReported) + 1);

}  // namespace

std::string_view text_of(BurnerPhase phase) {
    return kPhases.at(static_cast<std::size_t>(phase));
}

std::string_view text_of(PauseReason reason) {
    return kReasons.at(static_cast<std::size_t>(reason));
}

std::string_view text_of(BurnEnd end) {
    return kBurnEnds.at(static_cast<std::size_t>(end));
}

std::string_view text_of(PauseUntil until) {
    return kUntils.at(static_cast<std::size_t>(until));
}

std::string_view text_of(PauseEnd end) {
    return kPauseEnds.at(static_cast<std::size_t>(end));
}

std::string_view text_of(AsideCase aside) {
    return kAsideCases.at(static_cast<std::size_t>(aside));
}

std::string_view text_of(BurnerHint hint) {
    return kHints.at(static_cast<std::size_t>(hint));
}

bool is_paused(const BurnerReport& report) {
    const bool is_in_a_pause = report.phase == BurnerPhase::Resting || report.phase == BurnerPhase::Waiting;
    return report.is_on && is_in_a_pause && report.pause.until_s > report.now_s;
}

std::uint32_t minutes_left(const BurnerReport& report) {
    constexpr std::uint32_t kSecondsPerMinute = 60;
    const bool is_to_come = report.pause.until_s > report.now_s;
    return is_to_come ? (report.pause.until_s - report.now_s + kSecondsPerMinute - 1) / kSecondsPerMinute : 1;
}

}  // namespace ot3::control
