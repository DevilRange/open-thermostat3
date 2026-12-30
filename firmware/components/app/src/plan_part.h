#pragma once

#include <bitset>
#include <cstdint>
#include <optional>
#include <span>

#include "nvs_storage.h"
#include "ot3/room_schedule.h"
#include "ot3/settings.h"

namespace ot3::app {

/// Everything that moves the room setpoint by itself: the weekly schedule, boost, away and vacation, with their
/// storage. Belongs to the main loop. Whoever sets the setpoint for the user does it here and not in the settings
/// (B159).
class PlanPart {
public:
    /// `stored`: SettingsPart::places(). `text_buffer`: as for NvsStorage; it may be that of another storage of the
    /// same task.
    PlanPart(settings::Settings& settings, const StoragePair& stored, std::span<char> text_buffer)
        : settings_(settings), storage_(text_buffer), stored_(stored) {}

    /// After the settings were loaded. Without its storage it works too, but forgets a hold at the next restart.
    void start();
    /// In every pass, with the sensors of this pass.
    void pass(const schedule::Surroundings& surroundings);

    /// Nothing before start().
    [[nodiscard]] const schedule::Hold* hold() const { return plan_ ? &plan_->hold() : nullptr; }
    /// The settings whose value in use the storage has refused, for page and screen. The target of a hold is stored
    /// together with it, so RoomSp is among them as long as the hold or its end is refused.
    [[nodiscard]] std::bitset<settings::kCount> not_stored() const;
    /// Starts, replaces or ends a hold.
    [[nodiscard]] settings::Refusal request(const schedule::HoldRequest& wanted);
    /// The user's setpoint, within its limits.
    void set_setpoint(float value_c);
    /// Part of "Reset learned values", see RoomSchedule::forget_learned_rate().
    void forget_learned_rate();
    /// Minutes per kelvin that the schedule reckons with; 0 before start().
    [[nodiscard]] float minutes_per_k() const { return plan_ ? plan_->minutes_per_k() : 0.0F; }

    /// The room is being warmed up before a point of the schedule.
    [[nodiscard]] bool starts_early() const { return plan_ && plan_->starts_early(); }

    /// What the weekly schedule does next. It is worked out again only once a minute and after a changed setting.
    [[nodiscard]] const schedule::NextPoint& next_point();

private:
    struct Moment {
        std::uint32_t minute;
        std::uint32_t revision;  ///< of the settings
        friend bool operator==(const Moment&, const Moment&) = default;
    };

    settings::Settings& settings_;
    NvsStorage storage_;
    StoragePair stored_;
    std::optional<schedule::RoomSchedule> plan_;  // exists since start()
    schedule::NextPoint next_point_;
    std::optional<Moment> next_point_of_;
};

}  // namespace ot3::app
